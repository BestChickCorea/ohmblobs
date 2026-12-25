// SPDX-License-Identifier: MPL-2.0
// Ohmblobs from a computer: the messages (app/remote.inc). One copy, for everything that talks to it: the Controls page
// (panel.js), tools/make_controls.mjs and the page's tests. As FM 101's web/control/fm.js, with Ohmblobs's own ID.
//
// A link is { send(bytes), onmessage }: send takes a whole SysEx, F0 .. F7; onmessage is set here and called with each
// frame received.

export const PROTO = 1;
const HEAD = [0xF0, 0x7D, 0x4F, 0x42];                          // "OB"
const CMD = { hello: 1, describe: 2, dump: 3, set: 4, state: 5, act: 6, names: 7, text: 8, screen: 9, says: 10, pet: 11 };
export const ACT = { save: 2, note: 3, panic: 4, button: 5, turn: 6 };
export const BUTTONS = ['FX', 'SEL', 'ENV', 'LFO', 'EDIT', 'GLO', 'HOME', 'SAVE', 'ARP', 'SEQ', 'PLAY', 'REC', 'OCT-', 'OCT+'];   // plat.h B_*
export const ENCODERS = ['SELECT', 'ALGORITHM', 'PRESETS', 'K1', 'K2', 'K3', 'K4'];                                        // plat.h EN_*
export const B_PLAY = 10;
export const MODES = ['Home', 'Hatching', 'A game or an event', 'Settings', 'Your sounds', 'Another page'];
const two = v => [(v >> 7) & 127, v & 127], val = v => two(v + 8192), num = (d, i) => (d[i] << 7) | d[i + 1];
const str = d => String.fromCharCode(...d);
const cstrs = d => str(d).split('\0');

export class Ob {
  constructor(link) {
    this.link = link;
    this.waiting = null;
    this.chain = Promise.resolve();
    this.lost = false;
    link.onmessage = d => {
      const w = this.waiting;
      if (w && d.length > 5 && HEAD.every((h, i) => d[i] === h) && (d[4] === (w.cmd | 0x40) || d[4] === 0x7F)) {
        this.waiting = null; clearTimeout(w.timer);
        d[4] === 0x7F ? w.no(new Error(`The FM-1 didn't understand message ${d[5]}.`)) : w.yes(Array.from(d.slice(5, -1)));
      }
    };
  }
  /* one at a time: each answer belongs to the message before it */
  ask(cmd, body = [], ms = 1500) {
    const go = () => new Promise((yes, no) => {
      this.waiting = { cmd, yes, no, timer: setTimeout(() => { this.waiting = null; this.lost = true; no(new Error('The FM-1 did not answer.')); }, ms) };
      try { this.link.send([...HEAD, cmd, ...body, 0xF7]); } catch (e) { clearTimeout(this.waiting.timer); this.waiting = null; this.lost = true; no(e); }
    });
    const p = this.chain.then(go);
    this.chain = p.catch(() => {});
    return p;
  }
  /* HELLO, then every control described, then their values */
  async open(ms = 700) {
    const d = await this.ask(CMD.hello, [], ms);
    this.proto = d[0];
    this.version = str(d.slice(8));
    if (this.proto !== PROTO) throw new Error(`this FM-1 runs Ohmblobs ${this.version}, which speaks another version of the controls: update it, or this page`);
    this.voices = num(d, 3);
    await this.describe(num(d, 1));
    await this.read();
    return this;
  }
  /* the list again: a control's words and range can change (the knobs' names when the pet grows into another species) */
  async describe(n = this.controls.length) {
    this.controls = [];
    for (let i = 0; i < n; i++) {
      const q = await this.ask(CMD.describe, two(i)), s = cstrs(q.slice(8));
      this.controls.push({ i, scope: q[2], list: q[3], lo: num(q, 4) - 8192, hi: num(q, 6) - 8192, key: s[0], label: s[1], choices: q[3] === 1 ? s[2].split('\n') : null });
    }
    this.byKey = new Map(this.controls.map(c => [c.key, c]));
    return this.controls;
  }
  control(key) { const c = typeof key === 'string' ? this.byKey.get(key) : key; if (!c) throw new Error(`No control named ${key}.`); return c; }
  async read() { const d = await this.ask(CMD.dump); this.values = this.controls.map((c, i) => num(d, i * 2) - 8192); return this.values; }
  get(key) { return this.values[this.control(key).i]; }
  /* several at once, in order: [[key or control, value] ..] -> what each became */
  async set(list) {
    const cs = list.map(([k]) => this.control(k)), got = [];
    for (let at = 0; at < list.length; at += 60) {
      const d = await this.ask(CMD.set, list.slice(at, at + 60).flatMap(([, v], n) => [...two(cs[at + n].i), ...val(Math.round(v))]));
      cs.slice(at, at + 60).forEach((c, n) => got.push(this.values[c.i] = num(d, n * 2) - 8192));
    }
    return got;
  }
  /* how the screen writes every value of a control, lowest first */
  async texts(key) {
    const c = this.control(key), out = [];
    while (c.lo + out.length <= c.hi) {
      const d = await this.ask(CMD.text, [...two(c.i), ...val(c.lo + out.length)]), got = cstrs(d.slice(2)).slice(0, -1);
      if (!got.length) break;
      out.push(...got);
    }
    return out;
  }
  /* flags (unsaved, hatched, friend, singing, waiting, sandbox), mode, species, stage, voices, CPU %, load %, name */
  async state() {
    const d = await this.ask(CMD.state);
    return { unsaved: !!(d[0] & 1), hatched: !!(d[0] & 2), friend: !!(d[0] & 4), singing: !!(d[0] & 8), waiting: !!(d[0] & 16),
      sandbox: !!(d[0] & 32), mode: d[1], species: d[2], stage: d[3], voices: d[4], cpu: d[5], load: d[6], name: cstrs(d.slice(7))[0] };
  }
  async names() { const d = await this.ask(CMD.names, two(0)); return cstrs(d.slice(2)).slice(0, -1); }
  /* the caption as the FM-1 shows it: { top, bottom } (empty when none shows) */
  async says() { const s = cstrs(await this.ask(CMD.says)); return { top: s[0] ?? '', bottom: s[1] ?? '' }; }
  async act(what, ...args) {
    const d = await this.ask(CMD.act, [what, ...args]);
    if (d[1] === 1) throw new Error('Not now: the FM-1 is busy (a backup?). Try again in a moment.');
    if (d[1]) throw new Error('The FM-1 didn’t understand that.');
  }
  /* the screen in words */
  async screen() { return str(await this.ask(CMD.screen)); }
  /* how the pet is doing (app/remote.inc obr_pet) */
  async pet() {
    const d = await this.ask(CMD.pet), s = cstrs(d.slice(26));
    return { hatched: !!d[0], stage: d[1], species: d[2], preset: d[3], food: d[4], joy: d[5], clean: d[6], metal: d[7],
      metalStage: d[8], face: d[9], persona: d[10], leaning: d[11], hour: d[12], minute: d[13], root: d[14], mode: d[15],
      meals: d[16], ageH: num(d, 17), awards: d[19], lowest: d[20], keys: d[21], page: d[22], event: d[23], friend: d[24],
      room: d[25], name: s[0], speciesName: s[1], personaName: s[2], leaningName: s[3] };
  }
  save() { return this.act(ACT.save); }
  note(n, down) { return this.act(ACT.note, n, down ? 1 : 0); }
  turn(e, clicks) { return this.act(ACT.turn, typeof e === 'string' ? ENCODERS.indexOf(e) : e, 64 + clicks); }
  panic() { return this.act(ACT.panic); }
  button(b, down) { return this.act(ACT.button, typeof b === 'string' ? BUTTONS.indexOf(b) : b, down ? 1 : 0); }
}
