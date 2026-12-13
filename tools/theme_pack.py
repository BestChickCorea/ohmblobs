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

Marker dots (MARKERS below; themes/_templates/markers.*: the swatches for drawing apps): a dot of one of these exact
colours, drawn with a hard brush or pencil (no soft edge), marks a point on the drawing. The packer finds each dot
(its middle, in every frame), paints over it with the colours around it, and keeps the point:
    pivot   the pixel that sits on the anchor (in place of the catalog's or theme.json's default)
    eyes    one dot for each eye (or one dot between them); mouth, head, chin, hand, back: one dot each
A body's dots say where its face and the persona's props go, so a lanky body and a squat one each wear glasses on
their own faces; a frame without a dot keeps the first frame's.

The region's format (little-endian), read by app/pet_art.h:
    header   16 B   "THM1", version 2, packs, 0
    pack     32 B   name[20], sprites, 0, sprites' offset, 0          (each pack)
    sprite   32 B   id (FNV-1a of its name), w, h, frames, flags (1 tint), colours, pivot x, y,
                    palette's offset, rows' offset, tint mask's offset, points' offset (0: none) (sorted by id)
    points          frames x 8 (x, y) int16 from the image's top-left: eye l, eye r, mouth, head, chin, hand, back,
                    spare; -32768 where it has no dot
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
BUDGET = 32 * 4096 - 32          # app.h APP_RES_SECTORS 32, less the region's header (fm1-base device/res.c)
USER_ROOM = 16 * 4096 - 32       # a theme of your own on the FM-1 (app.c USER_THEME: one copy, less plat_file's head)

# the marker dots' colours (exact; a few steps off still counts), and their slots in the points table
MARKERS = [("pivot", (255, 0, 255)), ("eyes", (0, 255, 255)), ("mouth", (0, 255, 0)), ("head", (255, 255, 0)),
           ("chin", (0, 0, 255)), ("hand", (255, 128, 0)), ("back", (128, 0, 255))]
POINTS = ["eye_l", "eye_r", "mouth", "head", "chin", "hand", "back", "spare"]
NOPT = -32768


def marker_of(r, g, b):
    for name, (mr, mg, mb) in MARKERS:
        if abs(r - mr) <= 6 and abs(g - mg) <= 6 and abs(b - mb) <= 6:
            return name
    return None


def find_markers(im, frames, path):
    """the marker dots in each frame -> ([{name: [(x, y) per dot]} per frame], im with the dots painted over)"""
    W, h = im.size
    w = W // frames
    px = im.load()
    at = {}
    for y in range(h):
        for x in range(W):
            r, g, b, a = px[x, y]
            if a >= 128:
                m = marker_of(r, g, b)
                if m:
                    at[(x, y)] = m
    out = [dict() for _ in range(frames)]
    seen = set()
    for (x, y), m in sorted(at.items(), key=lambda t: (t[0][1], t[0][0])):   # each dot: its pixels, 8-connected
        if (x, y) in seen:
            continue
        blob, todo = [], [(x, y)]
        seen.add((x, y))
        while todo:
            q = todo.pop()
            blob.append(q)
            for dx in (-1, 0, 1):
                for dy in (-1, 0, 1):
                    n = (q[0] + dx, q[1] + dy)
                    if n not in seen and at.get(n) == m:
                        seen.add(n)
                        todo.append(n)
        cx = sum(q[0] for q in blob) / len(blob)
        cy = sum(q[1] for q in blob) / len(blob)
        f = min(int(cx) // w, frames - 1)
        out[f].setdefault(m, []).append((cx - f * w, cy))
    for f, d in enumerate(out):
        for m, dots in d.items():
            most = 2 if m == "eyes" else 1
            if len(dots) > most:
                raise SystemExit(f"{path}: frame {f + 1} has {len(dots)} {m} dots, at most {most}")
    left = dict(at)                                  # paint the dots over: the commonest colour around each pixel
    while left:
        done = {}
        for (x, y) in left:
            votes = {}
            for dx in (-1, 0, 1):
                for dy in (-1, 0, 1):
                    n = (x + dx, y + dy)
                    if n in left or not (0 <= n[0] < W and 0 <= n[1] < h):
                        continue
                    c = px[n]
                    c = c if c[3] >= 128 else (0, 0, 0, 0)
                    votes[c] = votes.get(c, 0) + 1
            if votes:
                done[(x, y)] = max(votes.items(), key=lambda t: (t[1], t[0][3]))[0]
        if not done:                                 # a dot with nothing around it
            for q in left:
                done[q] = (0, 0, 0, 0)
        for q, c in done.items():
            px[q] = c
            del left[q]
    return out, im


def points_of(marks, frames, scale, path):
    """the dots -> (the pivot or None, [8 (x, y) per frame] or None), in the screen's pixels"""
    pivot = None
    rows = []
    any_pt = False
    for f in range(frames):
        d = marks[f]
        if "pivot" in d and pivot is None:
            pivot = [round(d["pivot"][0][0] / scale), round(d["pivot"][0][1] / scale)]
        pts = [(NOPT, NOPT)] * 8
        eyes = sorted(d.get("eyes", []))
        if len(eyes) == 2:
            pts[0], pts[1] = eyes
        elif len(eyes) == 1:
            pts[0] = pts[1] = eyes[0]
        for i, m in ((2, "mouth"), (3, "head"), (4, "chin"), (5, "hand"), (6, "back")):
            if m in d:
                pts[i] = d[m][0]
        pts = [(NOPT, NOPT) if p[0] == NOPT else (round(p[0] / scale), round(p[1] / scale)) for p in pts]
        any_pt |= any(p[0] != NOPT for p in pts)
        rows.append(pts)
    if not any_pt:
        return pivot, None
    for f in range(1, frames):                       # a frame without a dot: the first frame's
        rows[f] = [rows[0][i] if rows[f][i][0] == NOPT else rows[f][i] for i in range(8)]
    return pivot, rows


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
            "bottom-left": (0, h - 1), "top-left": (0, 0)}[spec]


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
    if im.size[0] % frames:
        raise SystemExit(f"{path}: {im.size[0]} px wide is not {frames} frames of the same width")
    marks, im = find_markers(im, frames, path)       # before any shrink, which would blur the dots' colours
    dot_pivot, points = points_of(marks, frames, scale, path)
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
    pv = pivot_override or dot_pivot or pivot_of(e["pivot"], w, h)
    return dict(id=e["id"], w=w, h=h, frames=frames, tint=tint, pal=pal, mask=bytes(mask), rows=rows, pivot=pv,
                points=points)


def load_pack(d, name=None):
    """one folder of PNGs (and its theme.json) -> a pack"""
    cat = catalog()
    conf = json.loads((d / "theme.json").read_text()) if (d / "theme.json").exists() else {}
    sprites = []
    for f in sorted(d.glob("*.png")):
        m = re.fullmatch(r"(.+?)(?:@(\d+))?", f.stem)
        sid, frames = m[1], int(m[2] or 1)
        if sid not in cat:
            raise SystemExit(f"{f}: no sprite {sid!r} in themes/catalog.json")
        sprites.append(load_sprite(f, cat[sid], frames, conf.get("pivots", {}).get(sid), int(conf.get("draw_scale", 1))))
    return dict(name=name or conf.get("name", d.name.title()), order=conf.get("order", 99), dir=d.name, sprites=sprites)


def packs():
    out = [load_pack(d) for d in sorted(p for p in THEMES.iterdir() if p.is_dir() and not p.name.startswith("_"))]
    out.sort(key=lambda p: (p["order"], p["name"]))
    return out


def blob(ps):
    head = struct.pack("<4sHHI", b"THM1", 2, len(ps), 0)
    table_at = len(head)
    sprites_at = table_at + 32 * len(ps)
    nsp = sum(len(p["sprites"]) for p in ps)
    data_at = sprites_at + 32 * nsp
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
            pts_off = 0
            if s["points"]:
                while len(data) % 4:
                    data.append(0)
                pts_off = data_at + len(data)
                for fr in s["points"]:
                    for x, y in fr:
                        data += struct.pack("<hh", x, y)
            entries += struct.pack("<IHHBBHhhIIII", fnv1a(s["id"]), s["w"], s["h"], s["frames"], 1 if s["tint"] else 0,
                                   len(s["pal"]), s["pivot"][0], s["pivot"][1], pal_off, rows_off, mask_off, pts_off)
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
        for sp in p["sprites"]:
            if sp["points"]:
                got = [POINTS[i] for i in range(7) if sp["points"][0][i][0] != NOPT]
                print(f"           {sp['id']}: dots for {', '.join(got)}")
    print(f"theme    themes.bin {total} B of {BUDGET} ({100 * total // BUDGET}% of the region)")


# where the placeholder pet's face and props sit, from the foot (pet_draw.h critter()): the dots a body template starts with
BODY_DOTS = [("eyes", -16, -88), ("eyes", 16, -88), ("mouth", 0, -56), ("head", 0, -92), ("chin", 0, -44),
             ("hand", -52, -40), ("back", 0, -60)]


def dot(d, x, y, rgb, r=1):
    d.rectangle([x - r, y - r, x + r, y + r], fill=rgb + (255,))


def swatches(out):
    """the marker colours for drawing apps: a PNG, GIMP / Krita / Aseprite (.gpl), Photoshop (.aco), Procreate"""
    import colorsys
    import zipfile
    from PIL import Image, ImageDraw, ImageFont
    im = Image.new("RGB", (360, 30 * len(MARKERS) + 10), (250, 248, 240))
    d = ImageDraw.Draw(im)
    for i, (name, rgb) in enumerate(MARKERS):
        d.rectangle([10, 10 + i * 30, 34, 30 + i * 30], fill=rgb)
        d.text((46, 14 + i * 30), f"{name:6}  #{rgb[0]:02X}{rgb[1]:02X}{rgb[2]:02X}  rgb{rgb}", fill=(40, 40, 40))
    im.save(out / "markers.png")
    gpl = ["GIMP Palette", "Name: Theme pack markers", "Columns: 7", "#"]
    gpl += [f"{r:3} {g:3} {b:3}\tmarker {n}" for n, (r, g, b) in MARKERS]
    (out / "markers.gpl").write_text("\n".join(gpl) + "\n")
    aco = struct.pack(">HH", 1, len(MARKERS))
    for _, (r, g, b) in MARKERS:
        aco += struct.pack(">HHHHH", 0, r * 257, g * 257, b * 257, 0)
    (out / "markers.aco").write_bytes(aco)
    sw = []
    for _, (r, g, b) in MARKERS:
        h, sat, v = colorsys.rgb_to_hsv(r / 255, g / 255, b / 255)
        sw.append({"hue": h, "saturation": sat, "brightness": v, "alpha": 1, "colorSpace": 0})
    with zipfile.ZipFile(out / "markers.swatches", "w") as z:
        z.writestr("Swatches.json", json.dumps([{"name": "Theme pack markers", "swatches": sw}]))


def templates():
    from PIL import Image, ImageDraw
    out = THEMES / "_templates"
    out.mkdir(exist_ok=True)
    for f in out.glob("*.png"):
        f.unlink()
    col = dict(MARKERS)
    for e in CATALOG["sprites"]:
        w, h = e["max"]
        im = Image.new("RGBA", (w, h), (0, 0, 0, 0))
        d = ImageDraw.Draw(im)
        d.rectangle([0, 0, w - 1, h - 1], outline=(128, 128, 128, 90))     # the box: faint, not read (see-through)
        px, py = pivot_of(e["pivot"], w, h)
        if "body" in e["id"]:                                             # a body: where its face and props go
            for m, dx, dy in BODY_DOTS:
                dot(d, px + dx, py + dy, col[m])
        dot(d, min(max(px, 1), w - 2), min(max(py, 1), h - 2), col["pivot"])
        name = re.sub(r"\{(\d+)-(\d+)\}", "N", e["id"])
        im.save(out / f"{name}.png")
    swatches(out)
    (out / "README.txt").write_text(
        "Blank templates, one per sprite (themes/catalog.json): the largest the art may be.\n"
        "The coloured dots are markers (themes/README.md): magenta, the pivot (the pixel that sits on the anchor);\n"
        "on a body, cyan the eyes, green the mouth, yellow the top of the head, blue the chin, orange the hand,\n"
        "purple the back. Draw on a copy, move the dots to where they belong on your drawing (or leave them),\n"
        "and save it into a pack as ID.png (N: the number). The packer reads the dots and paints them over.\n"
        "markers.*: the dot colours as swatches for Procreate, Photoshop, GIMP, Krita, Aseprite.\n")
    print(f"templates {out}/ ({len(CATALOG['sprites'])} files and the marker swatches)")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out")
    ap.add_argument("--report", action="store_true")
    ap.add_argument("--templates", action="store_true")
    ap.add_argument("--thm", nargs=2, metavar=("DIR", "FILE"),
                    help="one folder of PNGs as a theme of your own: FILE (.thm) for the FM-1's theme slot "
                         "(tools: base/tools/fm1_companion.py put FILE mytheme.thm, or the Theme Studio page)")
    ap.add_argument("--name", help="with --thm: the theme's name (default: theme.json's, else the folder's)")
    a = ap.parse_args()
    if a.templates:
        templates()
        return
    if a.thm:
        p = load_pack(Path(a.thm[0]), a.name)
        b = blob([p])
        report([p], len(b))
        if len(b) > USER_ROOM:
            sys.exit(f"theme_pack: {len(b)} B is more than the theme slot holds ({USER_ROOM} B): smaller art, fewer "
                     "colours or frames")
        Path(a.thm[1]).write_bytes(b)
        print(f"theme    {a.thm[1]}: {len(b)} B of {USER_ROOM} ({100 * len(b) // USER_ROOM}% of the theme slot)")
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
