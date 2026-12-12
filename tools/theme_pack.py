#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Theme packs: the art. Each folder in themes/ (but _templates and others starting with _) is a pack: PNGs named by
the sprite they draw (themes/catalog.json), and an optional theme.json. This checks them against the catalog and packs
them all into the firmware's resource region (fm1-base: fm1.toml resources, read in place with plat_res), which the
firmware draws from, a placeholder wherever a pack has no art.

    tools/theme_pack.py --out DIR            DIR/themes.bin (the region's payload) and DIR/theme_ids.h
                                             (fm1.toml gen runs it before every build, DIR the build's gen directory)
    tools/theme_pack.py --report             what each pack holds, its bytes, and the room left
    tools/theme_pack.py --templates          themes/_templates/: a blank PNG for each sprite, its box and its pivot

A pack:
    themes/NAME/theme.json   {"name": "Sketchbook", "order": 1, "draw_scale": 1, "pivots": {"body": [64, 127]}}
                             (all optional; draw_scale 2-4: the PNGs are drawn that many times bigger and shrunk
                             here; pivots are in the screen's pixels, after the shrink)
    themes/NAME/ID.png       one sprite: body.png, s0.egg.png, room0.wall.png ...
    themes/NAME/ID@N.png     N frames side by side, each the same width: body@3.png (idle breathing)

The art: any PNG, RGBA. Transparent where alpha < 128. Up to 255 colours a sprite (more are reduced). Where the catalog
says tint, the grey pixels (r, g, b within 12 of each other) take the pet's fur colour, light greys light, dark greys
dark; coloured pixels stay as drawn (eyes, a tongue, outlines in colour).

The region's format (little-endian), read by app/pet_art.h:
    header   16 B   "THM1", version 1, packs, 0
    pack     32 B   name[20], sprites, 0, sprites' offset, 0          (each pack)
    sprite   28 B   id (FNV-1a of its name), w, h, frames, flags (1 tint), colours, pivot x, y,
                    palette's offset, rows' offset, tint mask's offset            (sorted by id)
    rows            frames x h offsets (u32, from the region's start) to each row: runs of a byte n then
                    n & 0x80: (n & 0x7F) + 1 pixels of the next byte's colour; else n + 1 bytes of colours. Colour 0 is
                    transparent. A row is w pixels.
    palette         RGB565 per colour; mask: a bit per colour (tint)
"""
import argparse
import json
import re
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
THEMES = ROOT / "themes"
CATALOG = json.loads((THEMES / "catalog.json").read_text())
BUDGET = 64 * 4096 - 32          # app.h APP_RES_SECTORS 64, less the region's header (fm1-base device/res.c)


def fnv1a(s):
    h = 0x811C9DC5
    for b in s.encode():
        h = ((h ^ b) * 0x01000193) & 0xFFFFFFFF
    return h


def expand(pattern):
    """room{0-7}.wall -> room0.wall ... room7.wall"""
    m = re.search(r"\{(\d+)-(\d+)\}", pattern)
    if not m:
        return [pattern]
    out = []
    for i in range(int(m[1]), int(m[2]) + 1):
        out += expand(pattern[:m.start()] + str(i) + pattern[m.end():])
    return out


def catalog():
    """every sprite id, with its entry (the fallback expanded alongside)"""
    out = {}
    for e in CATALOG["sprites"]:
        ids = expand(e["id"])
        fbs = expand(e["fallback"]) if "fallback" in e else [None] * len(ids)
        if len(fbs) == 1 and len(ids) > 1:
            fbs = fbs * len(ids)
        for i, fb in zip(ids, fbs):
            out[i] = dict(e, id=i, fallback=fb)
    return out


def frames_range(e):
    lo, _, hi = str(e.get("frames", "1")).partition("-")
    return int(lo), int(hi or lo)


def pivot_of(spec, w, h):
    if isinstance(spec, list):
        return spec[0], spec[1]
    return {"bottom-centre": (w // 2, h - 1), "centre": (w // 2, h // 2), "top-centre": (w // 2, 0),
            "bottom-left": (0, h - 1)}[spec]


def rle_row(px):
    out, i, n = bytearray(), 0, len(px)
    while i < n:
        j = i
        while j < n and j - i < 128 and px[j] == px[i]:
            j += 1
        if j - i >= 3:
            out += bytes([0x80 | (j - i - 1), px[i]])
            i = j
            continue
        j = i                                       # a literal stretch, up to 128, until a run of 3 starts
        while j < n and j - i < 128 and not (j + 2 < n and px[j] == px[j + 1] == px[j + 2]):
            j += 1
        j = max(j, i + 1)
        out += bytes([j - i - 1]) + bytes(px[i:j])
        i = j
    return bytes(out)


def load_sprite(path, e, frames, pivot_override, scale=1):
    from PIL import Image
    im = Image.open(path).convert("RGBA")
    if scale > 1:                                   # drawn bigger (theme.json draw_scale): down to the screen's pixels
        W0, h0 = im.size
        if W0 % (scale * frames) or h0 % scale:
            raise SystemExit(f"{path}: {W0} x {h0} does not divide by draw_scale {scale} (each frame)")
        im = im.resize((W0 // scale, h0 // scale), Image.Resampling.LANCZOS)
    W, h = im.size
    if W % frames:
        raise SystemExit(f"{path}: {W} px wide is not {frames} frames of the same width")
    w = W // frames
    mw, mh = e["max"]
    if w > mw or h > mh:
        raise SystemExit(f"{path}: {w} x {h}, the catalog allows {mw} x {mh} ({e['about']})")
    lo, hi = frames_range(e)
    if not lo <= frames <= hi:
        raise SystemExit(f"{path}: {frames} frames, the catalog allows {lo}-{hi}")
    px = list(im.get_flattened_data()) if hasattr(im, "get_flattened_data") else list(im.getdata())
    opaque = [(r, g, b) for (r, g, b, a) in px if a >= 128]
    colours = sorted(set(opaque))
    if len(colours) > 255:                          # more than a palette: reduced, transparency kept
        rgb = Image.new("RGB", im.size)
        rgb.putdata([(r, g, b) for (r, g, b, a) in px])
        q = rgb.quantize(colors=255, method=Image.Quantize.MEDIANCUT, dither=Image.Dither.NONE).convert("RGB")
        px = [(r, g, b, a) for (r, g, b), (_, _, _, a) in zip(q.getdata(), px)]
        colours = sorted({(r, g, b) for (r, g, b, a) in px if a >= 128})
    index = {c: i + 1 for i, c in enumerate(colours)}
    pal = [0] + [((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3) for (r, g, b) in colours]
    tint = bool(e.get("tint"))
    mask = bytearray((len(pal) + 7) // 8)
    if tint:
        for (r, g, b), i in index.items():
            if max(r, g, b) - min(r, g, b) <= 12:
                mask[i >> 3] |= 1 << (i & 7)
    idx = [index[(r, g, b)] if a >= 128 else 0 for (r, g, b, a) in px]
    rows = []
    for f in range(frames):
        for y in range(h):
            rows.append(rle_row(idx[y * W + f * w:y * W + f * w + w]))
    pv = pivot_override or pivot_of(e["pivot"], w, h)
    return dict(id=e["id"], w=w, h=h, frames=frames, tint=tint, pal=pal, mask=bytes(mask), rows=rows, pivot=pv)


def packs():
    cat = catalog()
    out = []
    for d in sorted(p for p in THEMES.iterdir() if p.is_dir() and not p.name.startswith("_")):
        conf = json.loads((d / "theme.json").read_text()) if (d / "theme.json").exists() else {}
        sprites = []
        for f in sorted(d.glob("*.png")):
            m = re.fullmatch(r"(.+?)(?:@(\d+))?", f.stem)
            sid, frames = m[1], int(m[2] or 1)
            if sid not in cat:
                raise SystemExit(f"{f}: no sprite {sid!r} in themes/catalog.json")
            sprites.append(load_sprite(f, cat[sid], frames, conf.get("pivots", {}).get(sid), int(conf.get("draw_scale", 1))))
        out.append(dict(name=conf.get("name", d.name.title()), order=conf.get("order", 99), dir=d.name, sprites=sprites))
    out.sort(key=lambda p: (p["order"], p["name"]))
    return out


def blob(ps):
    head = struct.pack("<4sHHI", b"THM1", 1, len(ps), 0)
    table_at = len(head)
    sprites_at = table_at + 32 * len(ps)
    nsp = sum(len(p["sprites"]) for p in ps)
    data_at = sprites_at + 28 * nsp
    data = bytearray()
    table, entries = bytearray(), bytearray()
    for p in ps:
        name = p["name"].upper().encode()[:19]
        table += struct.pack("<20sHHII", name, len(p["sprites"]), 0, sprites_at + len(entries), 0)
        for s in sorted(p["sprites"], key=lambda s: fnv1a(s["id"])):
            while len(data) % 4:
                data.append(0)
            pal_off = data_at + len(data)
            data += struct.pack(f"<{len(s['pal'])}H", *s["pal"])
            mask_off = data_at + len(data)
            data += s["mask"]
            while len(data) % 4:
                data.append(0)
            rows_off = data_at + len(data)
            first = rows_off + 4 * len(s["rows"])
            offs, at = [], first
            for r in s["rows"]:
                offs.append(at)
                at += len(r)
            data += struct.pack(f"<{len(offs)}I", *offs)
            for r in s["rows"]:
                data += r
            entries += struct.pack("<IHHBBHhhIII", fnv1a(s["id"]), s["w"], s["h"], s["frames"], 1 if s["tint"] else 0,
                                   len(s["pal"]), s["pivot"][0], s["pivot"][1], pal_off, rows_off, mask_off)
    out = head + table + entries + data
    while len(out) % 4:
        out += b"\0"
    return bytes(out)


def ids_header():
    lines = ["/* Generated by tools/theme_pack.py from themes/catalog.json: every sprite's id (FNV-1a of its name). */",
             "#pragma once"]
    for sid in catalog():
        lines.append(f"#define THM_{re.sub(r'[^A-Za-z0-9]', '_', sid).upper()} 0x{fnv1a(sid):08X}u")
    return "\n".join(lines) + "\n"


def report(ps, total):
    for p in ps:
        n = sum(len(s["pal"]) * 2 + len(s["mask"]) + 4 * len(s["rows"]) + sum(map(len, s["rows"])) for s in p["sprites"])
        print(f"theme    {p['name']}: {len(p['sprites'])} sprites, {n // 1024} KB ({p['dir']}/)")
    print(f"theme    themes.bin {total} B of {BUDGET} ({100 * total // BUDGET}% of the region)")


def templates():
    from PIL import Image, ImageDraw
    out = THEMES / "_templates"
    out.mkdir(exist_ok=True)
    for e in CATALOG["sprites"]:
        w, h = e["max"]
        im = Image.new("RGBA", (w, h), (0, 0, 0, 0))
        d = ImageDraw.Draw(im)
        d.rectangle([0, 0, w - 1, h - 1], outline=(255, 0, 255, 90))
        px, py = pivot_of(e["pivot"], w, h)
        d.line([px - 4, py, px + 4, py], fill=(255, 0, 255, 255))
        d.line([px, py - 4, px, py + 4], fill=(255, 0, 255, 255))
        name = re.sub(r"\{(\d+)-(\d+)\}", "N", e["id"])
        im.save(out / f"{name}.png")
    (out / "README.txt").write_text(
        "Blank templates, one per sprite (themes/catalog.json): the largest the art may be, with the pivot marked\n"
        "(the magenta cross: the pixel that sits on the anchor). Draw on a copy, erase the box and the cross, crop\n"
        "if you like (the pivot then moves: set it in theme.json), and save it into a pack as ID.png (N: the number).\n")
    print(f"templates {out}/ ({len(CATALOG['sprites'])} files)")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out")
    ap.add_argument("--report", action="store_true")
    ap.add_argument("--templates", action="store_true")
    a = ap.parse_args()
    if a.templates:
        templates()
        return
    ps = packs()
    b = blob(ps)
    if len(b) > BUDGET:
        report(ps, len(b))
        sys.exit(f"theme_pack: {len(b)} B is more than the region holds ({BUDGET} B): smaller art, fewer colours or frames")
    if a.out:
        out = Path(a.out)
        out.mkdir(parents=True, exist_ok=True)
        (out / "themes.bin").write_bytes(b)
        (out / "theme_ids.h").write_text(ids_header())
    report(ps, len(b))


if __name__ == "__main__":
    main()
