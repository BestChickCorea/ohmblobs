// A small PNG reader for the tests (Node has no canvas): 8-bit RGBA, RGB, grey, grey+alpha and palette, not interlaced.
import fs from "node:fs";
import zlib from "node:zlib";
export function readPNG(path) {
  const b = fs.readFileSync(path);
  let o = 8, w = 0, h = 0, depth = 0, type = 0, interlace = 0, plte = null, trns = null;
  const idat = [];
  while (o < b.length) {
    const n = b.readUInt32BE(o), t = b.toString("latin1", o + 4, o + 8), d = b.subarray(o + 8, o + 8 + n);
    if (t === "IHDR") { w = d.readUInt32BE(0); h = d.readUInt32BE(4); depth = d[8]; type = d[9]; interlace = d[12]; }
    else if (t === "PLTE") plte = d;
    else if (t === "tRNS") trns = d;
    else if (t === "IDAT") idat.push(d);
    o += 12 + n;
  }
  if (depth !== 8 || interlace) throw new Error(`${path}: only 8-bit, non-interlaced PNGs here`);
  const ch = { 0: 1, 2: 3, 3: 1, 4: 2, 6: 4 }[type], raw = zlib.inflateSync(Buffer.concat(idat)), stride = w * ch;
  const px = Buffer.alloc(h * stride);
  for (let y = 0; y < h; y++) {
    const f = raw[y * (stride + 1)], line = raw.subarray(y * (stride + 1) + 1, (y + 1) * (stride + 1));
    for (let x = 0; x < stride; x++) {
      const a = x >= ch ? px[y * stride + x - ch] : 0, up = y ? px[(y - 1) * stride + x] : 0, c = x >= ch && y ? px[(y - 1) * stride + x - ch] : 0;
      let v = line[x];
      if (f === 1) v += a; else if (f === 2) v += up; else if (f === 3) v += (a + up) >> 1;
      else if (f === 4) { const p = a + up - c, pa = Math.abs(p - a), pb = Math.abs(p - up), pc = Math.abs(p - c); v += pa <= pb && pa <= pc ? a : pb <= pc ? up : c; }
      px[y * stride + x] = v & 255;
    }
  }
  const data = new Uint8ClampedArray(w * h * 4);
  for (let i = 0; i < w * h; i++) {
    const s = i * ch;
    let r, g, bl, al = 255;
    if (type === 6) [r, g, bl, al] = [px[s], px[s + 1], px[s + 2], px[s + 3]];
    else if (type === 2) [r, g, bl] = [px[s], px[s + 1], px[s + 2]];
    else if (type === 0) r = g = bl = px[s];
    else if (type === 4) { r = g = bl = px[s]; al = px[s + 1]; }
    else { const k = px[s]; [r, g, bl] = [plte[k * 3], plte[k * 3 + 1], plte[k * 3 + 2]]; al = trns && k < trns.length ? trns[k] : 255; }
    data.set([r, g, bl, al], i * 4);
  }
  return { width: w, height: h, data };
}
