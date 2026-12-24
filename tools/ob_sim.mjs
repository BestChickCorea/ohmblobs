// SPDX-License-Identifier: MPL-2.0
// The firmware itself in place of an FM-1 (the emulator's app.wasm): a link for web/control/ob.js, for
// tools/make_controls.mjs and the Controls page's tests. Time passes only in run(ms), unless started with
// { live: true }. With { hatch: true } (the default) the egg is hatched first, as PLAY does, so the pet has a voice.
// (FM 101's tools/fm101-mcp/sim.mjs.)
import { readFileSync } from 'node:fs';

export function simLink(path, { live = false, hatch = true } = {}) {
  let mem = null, ms = 0;
  const wasi = {
    clock_time_get: (id, p, out) => { new DataView(mem.buffer).setBigUint64(out, BigInt(Math.round(ms * 1e6)), true); return 0; },
    fd_write: (fd, iov, n, out) => { new DataView(mem.buffer).setUint32(out, 0, true); return 0; },
    proc_exit: () => {},
  };
  const stub = new Proxy(wasi, { get: (t, k) => (k in t ? t[k] : () => 0) });
  const inst = new WebAssembly.Instance(new WebAssembly.Module(readFileSync(path)),
    { wasi_snapshot_preview1: stub, env: new Proxy({}, { get: () => () => 0 }) });
  const ex = inst.exports; mem = ex.memory;
  if (ex._initialize) ex._initialize();
  ex.web_master(2800); ex.web_buttons(0); ex.web_boot();
  const link = {
    ex, onmessage: null, sent: 0,
    get ms() { return ms; },
    run(t) {
      for (const end = ms + t; ms < end; ms += 128 / 44.1) ex.web_render(128);
      link.drain();
    },
    drain() {
      const n = ex.web_sx_out_len();
      if (!n) return;
      const all = new Uint8Array(mem.buffer, ex.web_sx_out_buf(), n).slice();
      ex.web_sx_out_clear();
      for (let a = 0, i = 0; i < all.length; i++) {
        if (all[i] === 0xF0) a = i;
        if (all[i] === 0xF7) { const f = all.slice(a, i + 1); queueMicrotask(() => link.onmessage && link.onmessage(f)); }
      }
    },
    send(bytes) {
      link.sent++;
      new Uint8Array(mem.buffer, ex.web_sx_in_buf(), bytes.length).set(bytes);
      if (ex.web_sx_in(bytes.length) < 0) throw new Error('not a frame');
      link.run(6);                       // (the main loop takes it at its next turn)
    },
    /* a knob turned on the FM-1 itself (EN_*: SELECT 0, ALGORITHM 1, PRESETS 2, K1..K4 3..6), with SEL held or not */
    turn(enc, d, sel = false) { if (sel) ex.web_buttons(2); link.run(30); ex.web_enc(enc, d); link.run(60); ex.web_buttons(0); link.run(30); },
    press(b) { ex.web_buttons(1 << b); link.run(80); ex.web_buttons(0); link.run(80); },
    writes: () => ex.web_store_writes(),
    close() { clearInterval(link.timer); },
  };
  link.run(900);
  if (hatch) { link.press(10); link.run(2400); link.press(10); link.run(2500); }
  if (live) { link.timer = setInterval(() => link.run(20), 20); link.timer.unref(); }
  return link;
}
