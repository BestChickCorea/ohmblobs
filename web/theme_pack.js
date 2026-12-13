// SPDX-License-Identifier: MPL-2.0
// Theme packs in the browser: tools/theme_pack.py's packer, line for line, so a folder of PNGs becomes the same
// .thm file the FM-1 reads (app/pet_art.h). The Theme Studio page uses it; tests/web/theme_pack_test.mjs checks it
// gives the Python's bytes for the Sketchbook pack.
//   ThemePack.catalog(catalogJson)                       -> {id: entry}
//   ThemePack.sprite(img, entry, frames, opts)           img {width, height, data: RGBA}; opts {pivot, scale, resize}
//   ThemePack.blob([{name, sprites}])                    -> Uint8Array (the region's or a .thm file's bytes)
//   ThemePack.parseName("body@3.png")                    -> {id: "body", frames: 3} or null
// A sprite's problems are thrown as Error with a message for people.
(function (root) {
  "use strict";
  const MARKERS = [["pivot", [255, 0, 255]], ["eyes", [0, 255, 255]], ["mouth", [0, 255, 0]], ["head", [255, 255, 0]],
    ["chin", [0, 0, 255]], ["hand", [255, 128, 0]], ["back", [128, 0, 255]]];
  const NOPT = -32768;

  function pyRound(x) {                   // Python's round(): halves to even
    const f = Math.floor(x), d = x - f;
    if (d < 0.5) return f;
    if (d > 0.5) return f + 1;
    return f % 2 === 0 ? f : f + 1;
  }
  function fnv1a(s) {
    let h = 0x811c9dc5;
    for (const b of new TextEncoder().encode(s)) h = Math.imul(h ^ b, 0x01000193) >>> 0;
    return h >>> 0;
  }
  function expand(p) {
    const m = /\{(\d+)-(\d+)\}/.exec(p);
    if (!m) return [p];
    let out = [];
    for (let i = +m[1]; i <= +m[2]; i++) out = out.concat(expand(p.slice(0, m.index) + i + p.slice(m.index + m[0].length)));
    return out;
  }
  function catalog(cat) {
    const out = {};
    for (const e of cat.sprites) {
      const ids = expand(e.id);
      let fbs = "fallback" in e ? expand(e.fallback) : ids.map(() => null);
      if (fbs.length === 1 && ids.length > 1) fbs = ids.map(() => fbs[0]);
      ids.forEach((id, i) => { out[id] = Object.assign({}, e, { id, fallback: fbs[i] }); });
    }
    return out;
  }
  function framesRange(e) {
    const s = String(e.frames == null ? "1" : e.frames), k = s.indexOf("-");
    return k < 0 ? [+s, +s] : [+s.slice(0, k), +(s.slice(k + 1) || s.slice(0, k))];
  }
  function pivotOf(spec, w, h) {
    if (Array.isArray(spec)) return [spec[0], spec[1]];
    return { "bottom-centre": [w >> 1, h - 1], "centre": [w >> 1, h >> 1], "top-centre": [w >> 1, 0],
      "bottom-left": [0, h - 1], "top-left": [0, 0] }[spec];
  }
  function parseName(file) {
    const m = /^(.+?)(?:@(\d+))?\.png$/i.exec(file);
    return m ? { id: m[1], frames: +(m[2] || 1) } : null;
  }
  function markerOf(r, g, b) {
    for (const [name, [mr, mg, mb]] of MARKERS)
      if (Math.abs(r - mr) <= 6 && Math.abs(g - mg) <= 6 && Math.abs(b - mb) <= 6) return name;
    return null;
  }

  // the marker dots in each frame, then the dots painted over with the colours around them (in place)
  function findMarkers(img, frames, label) {
    const W = img.width, h = img.height, w = Math.floor(W / frames), px = img.data;
    const at = new Map(), keyOf = (x, y) => y * W + x;
    for (let y = 0; y < h; y++)
      for (let x = 0; x < W; x++) {
        const o = (y * W + x) * 4;
        if (px[o + 3] >= 128) { const m = markerOf(px[o], px[o + 1], px[o + 2]); if (m) at.set(keyOf(x, y), m); }
      }
    const out = Array.from({ length: frames }, () => ({}));
    const seen = new Set();
    for (const [k0, m] of at) {           // (scan order: y, then x: as the Python's sorted keys)
      if (seen.has(k0)) continue;
      const blob = [], todo = [k0];
      seen.add(k0);
      while (todo.length) {
        const q = todo.pop(), qx = q % W, qy = Math.floor(q / W);
        blob.push([qx, qy]);
        for (let dx = -1; dx <= 1; dx++)
          for (let dy = -1; dy <= 1; dy++) {
            const nx = qx + dx, ny = qy + dy;
            if (nx < 0 || ny < 0 || nx >= W || ny >= h) continue;
            const n = keyOf(nx, ny);
            if (!seen.has(n) && at.get(n) === m) { seen.add(n); todo.push(n); }
          }
      }
      let sx = 0, sy = 0;
      for (const [x, y] of blob) { sx += x; sy += y; }
      const cx = sx / blob.length, cy = sy / blob.length, f = Math.min(Math.floor(cx / w), frames - 1);
      (out[f][m] = out[f][m] || []).push([cx - f * w, cy]);
    }
    out.forEach((d, f) => {
      for (const m in d) {
        const most = m === "eyes" ? 2 : 1;
        if (d[m].length > most) throw new Error(`${label}: frame ${f + 1} has ${d[m].length} ${m} dots, at most ${most}`);
      }
    });
    let left = new Map(at);               // paint the dots over: the commonest colour around each pixel
    while (left.size) {
      const done = new Map();
      for (const k of left.keys()) {
        const x = k % W, y = Math.floor(k / W), votes = new Map();
        for (let dx = -1; dx <= 1; dx++)
          for (let dy = -1; dy <= 1; dy++) {
            const nx = x + dx, ny = y + dy;
            if (left.has(keyOf(nx, ny)) || nx < 0 || ny < 0 || nx >= W || ny >= h) continue;
            const o = (ny * W + nx) * 4;
            const c = px[o + 3] >= 128 ? [px[o], px[o + 1], px[o + 2], px[o + 3]] : [0, 0, 0, 0], ck = c.join(",");
            const v = votes.get(ck);
            if (v) v.n++; else votes.set(ck, { c, n: 1 });
          }
        let best = null;                   // max by (count, alpha): the first of equals
        for (const v of votes.values())
          if (!best || v.n > best.n || (v.n === best.n && v.c[3] > best.c[3])) best = v;
        if (best) done.set(k, best.c);
      }
      if (!done.size) for (const k of left.keys()) done.set(k, [0, 0, 0, 0]);
      for (const [k, c] of done) { const o = k * 4; px[o] = c[0]; px[o + 1] = c[1]; px[o + 2] = c[2]; px[o + 3] = c[3]; left.delete(k); }
    }
    return out;
  }

  function pointsOf(marks, frames, scale) {
    let pivot = null, any = false;
    const rows = [];
    const sc = (p) => [pyRound(p[0] / scale), pyRound(p[1] / scale)];
    for (let f = 0; f < frames; f++) {
      const d = marks[f];
      if (d.pivot && pivot === null) pivot = sc(d.pivot[0]);
      const pts = Array.from({ length: 8 }, () => [NOPT, NOPT]);
      const eyes = (d.eyes || []).slice().sort((a, b) => a[0] - b[0] || a[1] - b[1]);
      if (eyes.length === 2) { pts[0] = eyes[0]; pts[1] = eyes[1]; }
      else if (eyes.length === 1) { pts[0] = eyes[0]; pts[1] = eyes[0]; }
      [[2, "mouth"], [3, "head"], [4, "chin"], [5, "hand"], [6, "back"]].forEach(([i, m]) => { if (d[m]) pts[i] = d[m][0]; });
      const r = pts.map((p) => (p[0] === NOPT ? [NOPT, NOPT] : sc(p)));
      if (r.some((p) => p[0] !== NOPT)) any = true;
      rows.push(r);
    }
    if (!any) return [pivot, null];
    for (let f = 1; f < frames; f++) rows[f] = rows[f].map((p, i) => (p[0] === NOPT ? rows[0][i] : p));
    return [pivot, rows];
  }

  function rleRow(px) {
    const out = [];
    let i = 0;
    const n = px.length;
    while (i < n) {
      let j = i;
      while (j < n && j - i < 128 && px[j] === px[i]) j++;
      if (j - i >= 3) { out.push(0x80 | (j - i - 1), px[i]); i = j; continue; }
      j = i;
      while (j < n && j - i < 128 && !(j + 2 < n && px[j] === px[j + 1] && px[j + 1] === px[j + 2])) j++;
      j = Math.max(j, i + 1);
      out.push(j - i - 1);
      for (let k = i; k < j; k++) out.push(px[k]);
      i = j;
    }
    return out;
  }

  function cmpRGB(a, b) { return a[0] - b[0] || a[1] - b[1] || a[2] - b[2]; }

  function medianCut(colours, n) {         // more than a palette's worth: n boxes, each its mean
    let boxes = [colours.slice()];
    while (boxes.length < n) {
      let bi = -1, bc = 0, br = -1;
      boxes.forEach((b, i) => {
        if (b.length < 2) return;
        for (let c = 0; c < 3; c++) {
          let lo = 255, hi = 0;
          for (const p of b) { lo = Math.min(lo, p[c]); hi = Math.max(hi, p[c]); }
          if (hi - lo > br) { br = hi - lo; bi = i; bc = c; }
        }
      });
      if (bi < 0) break;
      const b = boxes[bi].sort((x, y) => x[bc] - y[bc]), mid = b.length >> 1;
      boxes.splice(bi, 1, b.slice(0, mid), b.slice(mid));
    }
    const map = new Map();
    for (const b of boxes) {
      const m = [0, 1, 2].map((c) => Math.round(b.reduce((s, p) => s + p[c], 0) / b.length));
      for (const p of b) map.set(p.join(","), m);
    }
    return map;
  }

  // one PNG -> a sprite. opts: pivot (theme.json's override), scale (draw_scale), resize(img, w, h) -> img
  function sprite(img0, e, frames, opts = {}) {
    const label = `${e.id}${frames > 1 ? "@" + frames : ""}.png`, scale = opts.scale || 1;
    const img = { width: img0.width, height: img0.height, data: new Uint8ClampedArray(img0.data) };
    if (img.width % frames) throw new Error(`${label}: ${img.width} px wide is not ${frames} frames of the same width`);
    const marks = findMarkers(img, frames, label);
    const [dotPivot, points] = pointsOf(marks, frames, scale);
    let im = img;
    if (scale > 1) {
      if (img.width % (scale * frames) || img.height % scale)
        throw new Error(`${label}: ${img.width} x ${img.height} does not divide by draw scale ${scale} (each frame)`);
      if (!opts.resize) throw new Error(`${label}: drawn at ${scale}x, and nothing here can shrink it`);
      im = opts.resize(img, img.width / scale, img.height / scale);
    }
    const W = im.width, h = im.height, w = W / frames;
    const [mw, mh] = e.max;
    if (w > mw || h > mh) throw new Error(`${label}: ${w} x ${h}, the most for ${e.id} is ${mw} x ${mh} (${e.about})`);
    const [lo, hi] = framesRange(e);
    if (frames < lo || frames > hi) throw new Error(`${label}: ${frames} frames; ${e.id} takes ${lo === hi ? lo : lo + " to " + hi}`);
    const d = im.data, npx = W * h;
    const seen = new Map();
    for (let i = 0; i < npx; i++) if (d[i * 4 + 3] >= 128) { const k = d[i * 4] + "," + d[i * 4 + 1] + "," + d[i * 4 + 2]; if (!seen.has(k)) seen.set(k, [d[i * 4], d[i * 4 + 1], d[i * 4 + 2]]); }
    let colours = [...seen.values()].sort(cmpRGB);
    let remap = null;
    if (colours.length > 255) {
      remap = medianCut(colours, 255);
      const s2 = new Map();
      for (const c of remap.values()) s2.set(c.join(","), c);
      colours = [...s2.values()].sort(cmpRGB);
    }
    const index = new Map(colours.map((c, i) => [c.join(","), i + 1]));
    const pal = [0].concat(colours.map(([r, g, b]) => ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3)));
    const tint = !!e.tint, mask = new Uint8Array((pal.length + 7) >> 3);
    if (tint) colours.forEach(([r, g, b], i) => { if (Math.max(r, g, b) - Math.min(r, g, b) <= 12) mask[(i + 1) >> 3] |= 1 << ((i + 1) & 7); });
    const idx = new Uint8Array(npx);
    for (let i = 0; i < npx; i++) {
      if (d[i * 4 + 3] < 128) continue;
      let k = d[i * 4] + "," + d[i * 4 + 1] + "," + d[i * 4 + 2];
      if (remap) k = remap.get(k).join(",");
      idx[i] = index.get(k);
    }
    const rows = [];
    for (let f = 0; f < frames; f++)
      for (let y = 0; y < h; y++) rows.push(rleRow(Array.from(idx.subarray(y * W + f * w, y * W + f * w + w))));
    const pivot = opts.pivot || dotPivot || pivotOf(e.pivot, w, h);
    return { id: e.id, w, h, frames, tint, pal, mask, rows, pivot, points,
      colours: colours.length, reduced: !!remap, dots: points ? ["eye_l", "eye_r", "mouth", "head", "chin", "hand", "back"].filter((_, i) => points[0][i][0] !== NOPT) : [] };
  }

  function blob(packs) {                  // tools/theme_pack.py blob(): header, packs, sprites (by id), data
    const nsp = packs.reduce((s, p) => s + p.sprites.length, 0);
    const tableAt = 12, spritesAt = tableAt + 32 * packs.length, dataAt = spritesAt + 32 * nsp;
    const data = [], table = [], entries = [];
    const u16 = (a, v) => a.push(v & 255, v >> 8 & 255), i16 = (a, v) => u16(a, v & 0xffff);
    const u32 = (a, v) => a.push(v & 255, v >>> 8 & 255, v >>> 16 & 255, v >>> 24 & 255);
    const pad4 = () => { while (data.length % 4) data.push(0); };
    for (const p of packs) {
      const name = new TextEncoder().encode(p.name.toUpperCase()).slice(0, 19);
      for (let i = 0; i < 20; i++) table.push(i < name.length ? name[i] : 0);
      u16(table, p.sprites.length); u16(table, 0); u32(table, spritesAt + entries.length); u32(table, 0);
      for (const s of p.sprites.slice().sort((a, b) => fnv1a(a.id) - fnv1a(b.id))) {
        pad4();
        const palOff = dataAt + data.length;
        s.pal.forEach((c) => u16(data, c));
        const maskOff = dataAt + data.length;
        s.mask.forEach((b) => data.push(b));
        pad4();
        const rowsOff = dataAt + data.length;
        let at = rowsOff + 4 * s.rows.length;
        for (const r of s.rows) { u32(data, at); at += r.length; }
        for (const r of s.rows) for (const b of r) data.push(b);
        let ptsOff = 0;
        if (s.points) {
          pad4();
          ptsOff = dataAt + data.length;
          for (const fr of s.points) for (const [x, y] of fr) { i16(data, x); i16(data, y); }
        }
        u32(entries, fnv1a(s.id)); u16(entries, s.w); u16(entries, s.h); entries.push(s.frames, s.tint ? 1 : 0);
        u16(entries, s.pal.length); i16(entries, s.pivot[0]); i16(entries, s.pivot[1]);
        u32(entries, palOff); u32(entries, rowsOff); u32(entries, maskOff); u32(entries, ptsOff);
      }
    }
    const head = [0x54, 0x48, 0x4d, 0x31];   // "THM1", version 2, packs, 0
    u16(head, 2); u16(head, packs.length); u32(head, 0);
    const out = head.concat(table, entries, data);
    while (out.length % 4) out.push(0);
    return Uint8Array.from(out);
  }

  // a .thm read back: its packs and sprites (the page's preview draws from this, as the FM-1 does)
  function read(b) {
    const v = new DataView(b.buffer, b.byteOffset, b.byteLength);
    if (b.length < 12 || v.getUint32(0, true) !== 0x314d4854 || v.getUint16(4, true) !== 2) return null;
    const packs = [];
    for (let i = 0; i < v.getUint16(6, true); i++) {
      const t = 12 + 32 * i, name = new TextDecoder().decode(b.subarray(t, t + 20)).replace(/\0.*$/, "");
      const n = v.getUint16(t + 20, true), off = v.getUint32(t + 24, true), sprites = [];
      for (let j = 0; j < n; j++) {
        const o = off + 32 * j;
        sprites.push({ id: v.getUint32(o, true), w: v.getUint16(o + 4, true), h: v.getUint16(o + 6, true), frames: b[o + 8],
          tint: b[o + 9] & 1, npal: v.getUint16(o + 10, true), px: v.getInt16(o + 12, true), py: v.getInt16(o + 14, true),
          pal: v.getUint32(o + 16, true), rows: v.getUint32(o + 20, true), mask: v.getUint32(o + 24, true), pts: v.getUint32(o + 28, true) });
      }
      packs.push({ name, sprites });
    }
    return packs;
  }
  // one frame of a sprite read back, as RGBA (tint: an RGB565 fur colour for the grey pixels, as art_tint)
  function decode(b, s, frame = 0, tint = null) {
    const v = new DataView(b.buffer, b.byteOffset, b.byteLength), out = new Uint8ClampedArray(s.w * s.h * 4);
    const pal = [];
    for (let i = 0; i < s.npal; i++) {
      let c = v.getUint16(s.pal + 2 * i, true);
      if (tint != null && s.tint && (b[s.mask + (i >> 3)] >> (i & 7) & 1)) {
        const k = ((c >> 5) & 63) * 4;
        const r = Math.min(31, Math.floor((tint >> 11) * k / 196)), g = Math.min(63, Math.floor(((tint >> 5) & 63) * k / 196)), bb = Math.min(31, Math.floor((tint & 31) * k / 196));
        c = r << 11 | g << 5 | bb;
      }
      pal.push([(c >> 11) << 3, ((c >> 5) & 63) << 2, (c & 31) << 3]);
    }
    for (let y = 0; y < s.h; y++) {
      let r = v.getUint32(s.rows + 4 * ((frame % s.frames) * s.h + y), true), n = 0;
      while (n < s.w && r < b.length) {
        const c = b[r++];
        if (c & 0x80) { const val = b[r++]; for (let k = 0; k <= (c & 0x7f) && n < s.w; k++, n++) put(n, y, val); }
        else for (let k = 0; k <= c && n < s.w; k++, n++) put(n, y, b[r++]);
      }
    }
    function put(x, y, val) {
      if (!val || val >= pal.length) return;
      const o = (y * s.w + x) * 4;
      out[o] = pal[val][0]; out[o + 1] = pal[val][1]; out[o + 2] = pal[val][2]; out[o + 3] = 255;
    }
    return out;
  }

  const ThemePack = { catalog, sprite, blob, read, decode, parseName, fnv1a, framesRange, MARKERS };
  if (typeof module !== "undefined" && module.exports) module.exports = ThemePack;
  else root.ThemePack = ThemePack;
})(typeof globalThis !== "undefined" ? globalThis : this);
