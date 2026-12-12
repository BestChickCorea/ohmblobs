// Synthagotchi's app.wasm, driven headless the way the emulator page drives it (same imports, same calls):
// boot, hatch an egg, a key, the screen. Exit 0 = it starts, hatches, sounds and draws.
//   node tests/web/emu_smoke.mjs app/build/emu/app.wasm [screen.png]
import fs from "node:fs";
import zlib from "node:zlib";

const wasmPath = process.argv[2] || "app/build/emu/app.wasm";
const pngPath = process.argv[3];
let mem, t = 0n;
const wasi = {
  clock_time_get: (id, prec, out) => { new DataView(mem.buffer).setBigUint64(out, t, true); return 0; },
  fd_write: (fd, iov, n, out) => { new DataView(mem.buffer).setUint32(out, 0, true); return 0; },
  proc_exit: () => {},
};
const stub = new Proxy(wasi, { get: (o, k) => (k in o ? o[k] : () => 0) });
const env = new Proxy({}, { get: () => () => 0 });
const { instance } = await WebAssembly.instantiate(fs.readFileSync(wasmPath), { wasi_snapshot_preview1: stub, env });
const ex = instance.exports;
mem = ex.memory;
if (ex._initialize) ex._initialize();
ex.web_master(2800);
ex.web_buttons(0);
ex.web_boot();

let fails = 0;
const check = (ok, what) => { console.log((ok ? "  ok   " : "  FAIL ") + what); if (!ok) fails++; };
const render = (ms) => {
  let peak = 0;
  for (let i = 0; i < Math.ceil(ms * 44.1 / 128); i++) {
    ex.web_render(128);
    t += 2902494n;
    const l = new Float32Array(mem.buffer, ex.web_out_l(), 128);
    for (let k = 0; k < 128; k++) { if (Number.isNaN(l[k])) return NaN; peak = Math.max(peak, Math.abs(l[k])); }
  }
  return peak;
};
const B_PLAY = 10;
check(ex.web_nobj() === 3, `three store objects (the pet, the panel, your records) (got ${ex.web_nobj()})`);
check(render(1500) < 1e-3, "an egg is quiet");
const blits0 = ex.web_blits();
check(blits0 > 0, `it draws (blits ${blits0})`);
ex.web_enc(0, 1);                                   // SELECT: the next egg (Bellows)
render(100);
ex.web_keys(1 << 7);                                // C4 on its voice
const p1 = render(400);
ex.web_keys(0);
check(p1 > 0.01, `a key sounds (peak ${p1.toFixed(3)})`);
ex.web_buttons(1 << B_PLAY); render(100); ex.web_buttons(0);   // hatch
const sang = render(6000);
check(sang > 0.01 && !Number.isNaN(sang), `it hatches and sings its first song (peak ${sang.toFixed(3)})`);
check(ex.web_store_writes() > 0, `the new pet is saved (${ex.web_store_writes()} writes)`);
const fb = new Uint16Array(mem.buffer, ex.web_fb(), 57600);
let lit = 0;
for (let i = 0; i < 57600; i++) if (fb[i]) lit++;
check(lit > 50000, `the screen is drawn (${lit} non-black pixels)`);
const pix = () => { let h = 0; for (let i = 0; i < 57600; i++) h = (h * 31 + fb[i]) >>> 0; return h; };
ex.web_buttons(1 << 1); render(60); ex.web_enc(0, 1); render(60); ex.web_buttons(0);   // SEL + SELECT: the Sketchbook pack
render(400);
const sketched = pix();
ex.web_buttons(1 << 1); render(60); ex.web_enc(0, -1); render(60); ex.web_buttons(0);  // ... and back to the placeholders
render(400);
check(sketched !== pix(), "the theme packs are inside the page (SEL + SELECT changes the picture)");
if (pngPath) {
  const raw = Buffer.alloc(240 * (240 * 3 + 1));
  for (let y = 0; y < 240; y++) for (let x = 0; x < 240; x++) {
    const w = fb[y * 240 + x], v = ((w & 0xff) << 8) | (w >> 8), o = y * (240 * 3 + 1) + 1 + x * 3;
    raw[o] = (v >> 11) << 3; raw[o + 1] = ((v >> 5) & 63) << 2; raw[o + 2] = (v & 31) << 3;
  }
  const crc = (b) => { let c = ~0; for (const x of b) { c ^= x; for (let k = 0; k < 8; k++) c = (c >>> 1) ^ (0xEDB88320 & -(c & 1)); } return ~c >>> 0; };
  const chunk = (type, data) => { const l = Buffer.alloc(4); l.writeUInt32BE(data.length); const td = Buffer.concat([Buffer.from(type), data]); const c = Buffer.alloc(4); c.writeUInt32BE(crc(td)); return Buffer.concat([l, td, c]); };
  const ihdr = Buffer.alloc(13); ihdr.writeUInt32BE(240, 0); ihdr.writeUInt32BE(240, 4); ihdr[8] = 8; ihdr[9] = 2;
  fs.writeFileSync(pngPath, Buffer.concat([Buffer.from([137, 80, 78, 71, 13, 10, 26, 10]), chunk("IHDR", ihdr), chunk("IDAT", zlib.deflateSync(raw)), chunk("IEND", Buffer.alloc(0))]));
}
console.log(fails ? `${fails} FAILED` : "all ok");
process.exit(fails ? 1 : 0);
