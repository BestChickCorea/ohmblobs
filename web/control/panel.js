// SPDX-License-Identifier: MPL-2.0
// Ohmblobs's Controls, live over USB, on one screen: the main knobs, a picture of how its sound is made (which is the
// menu), and one editor for the part you pick. "All controls" is every control at once. The controls are the FM-1's
// own (ob.js asks it); before one is connected the page shows controls.json, the firmware inside this page with a newly
// hatched pet. What you change here is held on the FM-1 until Save. The same page as FM 101's, Subtract 101's and
// Hivegrind's Controls (their web/control/panel.js), with Ohmblobs's own picture.
import { Ob, B_PLAY, MODES } from './ob.js';
import { askAll } from '../../base/web/fm1ports.js';

const SNAP = /*SNAP*/null;                                      // controls.json
const $ = (tag, props = {}, ...kids) => { const e = document.createElement(tag); for (const [k, v] of Object.entries(props)) (k in e && !k.startsWith('aria')) ? (e[k] = v) : e.setAttribute(k, v); e.append(...kids.filter(k => k !== null && k !== undefined)); return e; };
const NS = 'http://www.w3.org/2000/svg';
const S = (tag, attrs = {}, ...kids) => { const e = document.createElementNS(NS, tag); for (const [k, v] of Object.entries(attrs)) e.setAttribute(k, v); e.append(...kids); return e; };
const KEEP = new Set(['FM', 'LFO']);
const an = w => (/^[AEIOU]/i.test(w) ? `an ${w}` : `a ${w}`);
const nice = s => s.split(' ').map((w, n) => KEEP.has(w) ? w : n ? w.toLowerCase() : w.charAt(0) + w.slice(1).toLowerCase()).join(' ').replace(/'S\b/i, '’s').replace(/'s\b/, '’s');
const root = document.getElementById('obc');
const reduced = matchMedia('(prefers-reduced-motion: reduce)');

/* ---- the sound, as the picture shows it: each part, and the controls its editor holds ---- */
const MAIN = ['tempo', 'tone', 'mutation', 'pitch', 'echo'];   // its knobs that change the sound most (SEL + a knob, ALGORITHM)
const PICKER = 'voice';                                         // the top bar's sound picker: the pet's Preset DNA
const ENV = ['sound.attack', 'sound.decay', 'sound.sustain', 'sound.release'];
const PARTS = [
  { id: 'pet', name: 'Pet voice', keys: [...ENV, 'sound.p1', 'sound.p2', 'sound.p3', 'sound.p4', 'sound.vibrato', 'sound.level', 'pitch', 'colour'],
    about: 'Its own voice: the species, the Preset DNA you picked above, and your edits to it. Drag the envelope, or use its handles with the arrow keys.' },
  { id: 'friend', name: 'Friend', keys: ['friend.pitch', 'friend.colour'], about: 'A visiting friend’s voice and colour. Its controls show while a friend is over (ARP rings one).' },
  { id: 'keys', name: 'Your keys', keys: ['keys.instrument', 'tone'], about: 'What you play on the FM-1’s keys, and how bright it sounds.' },
  { id: 'outside', name: 'Outside', keys: ['weather'], about: 'The weather outside the window. Rain can be heard.' },
  { id: 'mix', name: 'The Mix', keys: ['settings.mix_helper', 'mix.evener', 'mix.threshold', 'mix.ratio', 'mix.attack', 'mix.release', 'mix.makeup', 'mix.soft_top', 'mix.fm_ease', 'mix.ceiling', 'mix.limit_release'],
    about: 'Everything meets here. The helper evens you and the pet out and softens the top; the limiter is always on.' },
  { id: 'echo', name: 'Echo', keys: ['echo'], about: 'An echo after the mix, on everything.' },
];
const HELPER_ONLY = /^mix\.(evener|threshold|ratio|attack|release|makeup|soft_top|fm_ease)$/;   // (the limiter's two always work)
const SET_EXCLUDE = new Set(['settings.mix_helper']);           // (a sound control: it lives in The Mix)
const GROUPS = [['Main', c => MAIN.includes(c.key) || c.key === PICKER], ...PARTS.map(p => [p.name, c => p.keys.includes(c.key)]),
  ['Settings', c => c.scope === 1 && !SET_EXCLUDE.has(c.key)]];

let ob = null, link = null, access = null, live = false, spec = SNAP.controls, values = SNAP.values.slice(), state = { ...SNAP.state, friend: false, unsaved: false };
let words = new Map(Object.entries(SNAP.texts)), part = 'pet', view = 'main', timer = 0, busy = false, dragging = null;
const waiting = new Map();                                      // control -> its newest value, until sent
const painters = new Map();                                     // control -> [fn(value)] that show it
const ui = {};
const byKey = k => spec.find(c => c.key === k);
const at = k => { const c = byKey(k); return c ? values[c.i] : undefined; };

/* ---- what "saved" is: the values when the sound was loaded (connected) or last saved, each voice's sound too ---- */
let base = values.slice(), baseVoice = new Map(), editsVoice = new Map(), undo = [], comparing = null;
const isSound = c => c.key.startsWith('sound.');
const soundOf = () => spec.filter(isSound).map(c => [c.i, values[c.i]]);
function rebase() { base = values.slice(); baseVoice = new Map([[at(PICKER), soundOf()]]); editsVoice = new Map(); undo = []; tools(); }
function voiceSeen(v) { if (!baseVoice.has(v)) baseVoice.set(v, soundOf()); }      // (a voice's sound, the first time it's seen)
const baseOf = c => (isSound(c) ? (baseVoice.get(at(PICKER)) ?? []).find(([i]) => i === c.i)?.[1] ?? base[c.i] : base[c.i]);

const say = (t, bad) => { ui.status.textContent = t; ui.status.classList.toggle('bad', !!bad); };
function reads(c, v) {
  if (c.choices) return c.choices[v - c.lo] ?? String(v);
  return words.get(c.key)?.[v - c.lo] ?? String(v);
}

/* ---- sending: one message under way at a time, each control's newest value in the next ---- */
function put(c, v) {
  v = Math.min(c.hi, Math.max(c.lo, Math.round(v)));
  if (c.key === PICKER && v !== values[c.i]) { editsVoice.set(values[c.i], soundOf()); }
  values[c.i] = v; paint(c);
  if (live) { waiting.set(c, v); pump(); }
}
async function pump() {
  if (busy || !live) return;
  busy = true;
  try {
    while (waiting.size) {
      const list = [...waiting.entries()];
      waiting.clear();
      const hadVoice = list.some(([c]) => c.key === PICKER);
      const got = await ob.set(list);
      list.forEach(([c, v], n) => { if (!waiting.has(c)) { values[c.i] = got[n]; if (dragging !== c || got[n] !== v) paint(c); } });
      if (hadVoice) { await ob.read(); values = ob.values.slice(); voiceSeen(at(PICKER)); spec.forEach(paint); }
      await says();
    }
  } catch (e) { lost(e); }
  busy = false;
  tools();
}
const paint = c => { (painters.get(c) || []).forEach(f => f(values[c.i])); if (c.key === 'settings.mix_helper') shown(); if (ENV.includes(c.key)) envelope.draw(); };

/* ---- undo: a drag is one step (every control it moved), as are a reset, a choice, a key press ---- */
let open = null;                                                // the step being made: Map control -> its value before
function begin(cs) { if (!open) open = new Map(); for (const c of cs) if (!open.has(c)) open.set(c, values[c.i]); }
function end() {
  if (!open) return;
  const step = [...open].filter(([c, v]) => values[c.i] !== v).map(([c, v]) => [c, v]);
  open = null;
  if (step.length) { undo.push(step); if (undo.length > 100) undo.shift(); }
  tools();
}
function change(c, v) { begin([c]); put(c, v); end(); }
function undoOne() {
  const step = undo.pop();
  if (!step) return;
  for (const [c, v] of step) put(c, v);
  say(`Undone: ${step.map(([c]) => nice(c.label)).join(', ')}.`);
  tools();
}
function reset(c) {
  const v = baseOf(c);
  if (values[c.i] === v) return;
  change(c, v);
  say(`${nice(c.label)}: back to ${reads(c, v)}, as it was saved.`);
}

/* ---- compare: the saved sound, then your edits again (each voice you touched, its own) ---- */
function soundList(voiceMap, voiceNow, others) {
  const voice = byKey(PICKER), list = [];
  for (const [v, snd] of voiceMap) if (v !== voiceNow) list.push([voice, v], ...snd.map(([i, x]) => [spec[i], x]));
  list.push([voice, voiceNow], ...(voiceMap.get(voiceNow) ?? []).map(([i, x]) => [spec[i], x]), ...others);
  return list;
}
async function compare() {
  if (!live || busy) return;
  const others = vals => spec.filter(c => c.scope === 0 && !isSound(c) && c.key !== PICKER).map(c => [c, vals[c.i]]);
  try {
    busy = true;
    if (!comparing) {
      editsVoice.set(at(PICKER), soundOf());
      comparing = { values: values.slice(), voices: new Map(editsVoice) };
      await ob.set(soundList(baseVoice, base[byKey(PICKER).i], others(base)));
      say('Comparing: this is the saved sound. Press Compare again to hear your edits.');
    } else {
      const c = comparing;
      comparing = null;
      await ob.set(soundList(c.voices, c.values[byKey(PICKER).i], others(c.values)));
      say('Back to your edits.');
    }
    await ob.read(); values = ob.values.slice(); spec.forEach(paint);
  } catch (e) { lost(e); }
  busy = false;
  tools(); lock();
}
async function save() {
  if (!live || comparing) return;
  try { await ob.save(); rebase(); say('Saved on the FM-1.'); } catch (e) { ob.lost ? lost(e) : say(e.message, true); }
  follow();
}

/* ---- a control: buttons (5 choices or fewer), a menu (more), or a slider; a reset beside it ---- */
function control(c, opts = {}) {
  const id = `obc-c${c.i}${opts.tag ?? ''}`, row = $('div', { className: 'obc-c' });
  const lab = $('label', { htmlFor: id, id: `${id}-l` }, nice(c.label));
  const resetB = $('button', { type: 'button', className: 'obc-reset', title: 'Back to the saved value', 'aria-label': `Reset ${nice(c.label)} to the saved value` }, '↺');
  resetB.onclick = () => reset(c);
  let shows;
  const named = c.choices ?? (c.list === 2 ? (words.get(c.key) ?? []) : null);
  if (named && named.length <= 5) {
    const g = $('div', { className: 'obc-seg', role: 'radiogroup', 'aria-labelledby': `${id}-l`, id });
    const bs = named.map((t, n) => {
      const b = $('button', { type: 'button', role: 'radio', 'aria-checked': 'false' }, t);
      b.onclick = () => change(c, c.lo + n);
      b.onkeydown = e => {
        const d = { ArrowRight: 1, ArrowDown: 1, ArrowLeft: -1, ArrowUp: -1 }[e.key];
        if (!d) return;
        e.preventDefault(); const m = Math.min(named.length - 1, Math.max(0, n + d)); change(c, c.lo + m); bs[m].focus();
      };
      return b;
    });
    g.append(...bs);
    lab.htmlFor = '';
    shows = v => bs.forEach((b, n) => { const on = c.lo + n === v; b.setAttribute('aria-checked', on); b.tabIndex = on ? 0 : -1; });
    row.append(lab, resetB, g);
    row.classList.add('obc-wide');
  } else if (named) {
    const s = $('select', { id }, ...named.map((t, n) => $('option', { value: c.lo + n }, t)));
    s.onchange = () => change(c, +s.value);
    shows = v => { s.value = v; };
    row.append(lab, resetB, s);
    row.classList.add('obc-wide');
  } else {
    const r = $('input', { type: 'range', id, min: c.lo, max: c.hi, step: 1 }), o = $('output', { htmlFor: id });
    r.oninput = () => { if (dragging !== c) { dragging = c; begin([c]); } put(c, +r.value); };
    r.onchange = () => { dragging = null; end(); };
    r.onblur = () => { if (dragging === c) { dragging = null; end(); } };
    shows = v => { r.value = v; o.textContent = reads(c, v); r.setAttribute('aria-valuetext', o.textContent); };
    row.append(lab, o, resetB, r);
  }
  row.ondblclick = e => { if (!e.target.closest('button')) reset(c); };
  const f = v => { shows(v); resetB.disabled = !live || values[c.i] === baseOf(c); row.classList.toggle('obc-changed', values[c.i] !== baseOf(c)); };
  painters.set(c, [...(painters.get(c) || []), f]);
  row.dataset.key = c.key;
  return row;
}

/* ---- the envelope: one shape, three handles (attack; decay and sustain; release), each a slider for the keys ---- */
const envelope = {
  el: null, handles: [], text: null,
  build() {
    const cs = ENV.map(byKey);
    if (cs.some(c => !c)) return null;
    const W = 360, H = 110, P = 22;
    const svg = S('svg', { viewBox: `0 0 ${W} ${H + 2 * P}`, class: 'obc-env', role: 'group', 'aria-label': 'Envelope: attack, decay, sustain, release' });
    const area = S('path', { class: 'obc-env-fill' }), line = S('path', { class: 'obc-env-line' }), sus = S('line', { class: 'obc-env-sus' });
    svg.append(S('line', { x1: P, y1: H + P, x2: W - P, y2: H + P, class: 'obc-env-floor' }), area, line, sus);
    const seg = (W - 2 * P - 60) / 3, x = v => (v / 127) * seg, y = s => P + (1 - s / 127) * H;
    const pts = () => {
      const [a, d, s, r] = cs.map(c => values[c.i]);
      const xa = P + x(a), xd = xa + x(d), xs = xd + 60, xr = xs + x(r);
      return { xa, xd, xs, xr, ys: y(s), y0: H + P, top: P };
    };
    const names = ['Attack', 'Decay and sustain', 'Release'];
    const what = [[cs[0]], [cs[1], cs[2]], [cs[3]]];
    this.handles = what.map((hc, n) => {
      const g = S('g', { class: 'obc-env-h', tabindex: 0, role: 'slider', 'aria-label': names[n], 'aria-valuemin': hc[0].lo, 'aria-valuemax': hc[0].hi },
        S('circle', { r: 22, class: 'obc-hit' }), S('circle', { r: 13, class: 'obc-ring' }), S('circle', { r: 7, class: 'obc-dot' }));
      const drag = e => {
        const box = svg.getBoundingClientRect(), sx = W / box.width, px = (e.clientX - box.left) * sx, py = (e.clientY - box.top) * sx, p = pts();
        const from = n === 0 ? P : n === 1 ? p.xa : p.xs;
        put(hc[0], ((px - from) / seg) * 127);
        if (n === 1) put(cs[2], (1 - (py - P) / H) * 127);
      };
      g.onpointerdown = e => { if (!live || g.getAttribute('aria-disabled') === 'true') return; e.preventDefault(); g.setPointerCapture(e.pointerId); dragging = hc[0]; begin(hc); g.focus(); g.onpointermove = drag; };
      g.onpointerup = g.onpointercancel = () => { g.onpointermove = null; dragging = null; end(); };
      g.onkeydown = e => {
        if (!live || g.getAttribute('aria-disabled') === 'true') return;
        const big = e.shiftKey ? 8 : 1, k = e.key;
        let c = hc[0], d = 0;
        if (k === 'ArrowRight') d = big; else if (k === 'ArrowLeft') d = -big;
        else if (n === 1 && (k === 'ArrowUp' || k === 'ArrowDown')) { c = cs[2]; d = k === 'ArrowUp' ? big : -big; }
        else if (k === 'Home' || k === 'End') d = k === 'Home' ? -999 : 999;
        else return;
        e.preventDefault(); change(c, values[c.i] + d);
      };
      g.ondblclick = () => { begin(hc); hc.forEach(c => put(c, baseOf(c))); end(); };
      return g;
    });
    svg.append(...this.handles);
    this.draw = () => {
      const p = pts();
      line.setAttribute('d', `M${P},${p.y0} L${p.xa},${p.top} L${p.xd},${p.ys} L${p.xs},${p.ys} L${p.xr},${p.y0}`);
      area.setAttribute('d', `M${P},${p.y0} L${p.xa},${p.top} L${p.xd},${p.ys} L${p.xs},${p.ys} L${p.xr},${p.y0} Z`);
      sus.setAttribute('x1', p.xd); sus.setAttribute('x2', p.xs); sus.setAttribute('y1', p.ys); sus.setAttribute('y2', p.ys);
      [[p.xa, p.top], [p.xd, p.ys], [p.xr, p.y0]].forEach(([cx, cy], n) => { this.handles[n].setAttribute('transform', `translate(${cx.toFixed(1)},${cy.toFixed(1)})`); });
      what.forEach((hc, n) => {
        const t = hc.map(c => `${nice(c.label)} ${reads(c, values[c.i])}`).join(', ');
        this.handles[n].setAttribute('aria-valuenow', values[hc[0].i]); this.handles[n].setAttribute('aria-valuetext', t);
      });
      this.vals.forEach((o, n) => { o.textContent = reads(cs[n], values[cs[n].i]); });
    };
    this.vals = cs.map(() => $('output', {}));
    const legend = $('dl', { className: 'obc-env-vals' }, ...cs.flatMap((c, n) => [$('dt', {}, nice(c.label)), $('dd', {}, this.vals[n])]));
    const resetB = $('button', { type: 'button', className: 'obc-reset', 'aria-label': 'Reset the envelope to the saved sound', title: 'Back to the saved envelope' }, '↺');
    resetB.onclick = () => { begin(cs); cs.forEach(c => put(c, baseOf(c))); end(); };
    this.resetB = resetB;
    this.el = $('div', { className: 'obc-envbox' }, $('div', { className: 'obc-envhead' }, $('span', {}, 'Envelope'), resetB), svg, legend);
    this.draw();
    return this.el;
  },
  draw() {},
};

/* ---- the picture: the pet's band, as a map of the sound. It is the menu ---- */
const SPOTS = { pet: [92, 44], friend: [92, 118], keys: [92, 192], outside: [92, 266], mix: [282, 155], echo: [404, 155], out: [492, 155] };
const LOOK = { pet: 'accent', friend: 'berry', keys: 'teal', outside: 'dim', mix: 'accent', echo: 'teal' };
function picture() {
  const svg = S('svg', { viewBox: '0 0 530 310', class: 'obc-pic', role: 'radiogroup', 'aria-label': 'How the sound is made: pick a part to edit it' });
  const arrows = S('g', { class: 'obc-wires', 'aria-hidden': 'true' });
  const wire = (a, b, w) => { const [x1, y1] = SPOTS[a], [x2, y2] = SPOTS[b]; arrows.append(S('path', { d: `M${x1 + w},${y1} C${x1 + w + 50},${y1} ${x2 - 100},${y2} ${x2 - 58},${y2}`, 'marker-end': 'url(#obc-arrow)', 'data-from': a })); };
  ['pet', 'friend', 'keys', 'outside'].forEach(p => wire(p, 'mix', 58)); wire('mix', 'echo', 54); wire('echo', 'out', 50);
  svg.append(S('defs', {}, S('marker', { id: 'obc-arrow', viewBox: '0 0 10 10', refX: 9, refY: 5, markerWidth: 7, markerHeight: 7, orient: 'auto-start-reverse' }, S('path', { d: 'M0,0 L10,5 L0,10 z', class: 'obc-arrowhead' }))), arrows);
  ui.spots = PARTS.map((p, n) => {
    const [cx, cy] = SPOTS[p.id], round = p.id !== 'mix' && p.id !== 'echo';
    const shape = round ? S('path', { d: blob(cx, cy, 58, 31, n), class: 'obc-shape' })
      : S('rect', { x: cx - 54, y: cy - 36, width: 108, height: 72, rx: 20, class: 'obc-shape' });
    const name = S('text', { x: cx, y: cy + 1, 'text-anchor': 'middle', class: 'obc-name' }, p.name);
    const tag = S('text', { x: cx, y: cy + 19, 'text-anchor': 'middle', class: 'obc-tag' }, '');
    const mark = S('text', { x: round ? cx - 72 : cx, y: round ? cy + 6 : cy - 44, 'text-anchor': 'middle', class: 'obc-mark' }, round ? '▶' : '▼');
    const g = S('g', { class: `obc-spot obc-k-${LOOK[p.id]}`, role: 'radio', tabindex: -1, 'aria-checked': 'false', 'aria-label': p.name, 'data-part': p.id }, shape, name, tag, mark);
    g.onclick = () => pick(p.id, true);
    g.onkeydown = e => {
      const d = { ArrowRight: 1, ArrowDown: 1, ArrowLeft: -1, ArrowUp: -1 }[e.key];
      if (e.key === 'Enter' || e.key === ' ') { e.preventDefault(); pick(p.id, true); return; }
      if (!d) return;
      e.preventDefault(); const m = (n + d + PARTS.length) % PARTS.length; pick(PARTS[m].id, true); ui.spots[m].g.focus();
    };
    svg.append(g);
    return { g, tag, id: p.id };
  });
  const [ox, oy] = SPOTS.out;
  svg.append(S('g', { class: 'obc-out', 'aria-hidden': 'true' },
    S('path', { d: `M${ox - 22},${oy - 12} h12 l16,-14 v52 l-16,-14 h-12 z`, class: 'obc-shape' }),
    S('path', { d: `M${ox + 14},${oy - 10} q10,10 0,20 M${ox + 20},${oy - 18} q18,18 0,36`, class: 'obc-waves' }),
    S('text', { x: ox, y: oy + 50, 'text-anchor': 'middle', class: 'obc-tag' }, 'Out')));
  return svg;
}
function blob(cx, cy, rx, ry, seed) {                           // a soft, slightly lumpy oval (each part its own)
  const k = [0.05, -0.04, 0.05, -0.05, 0.03, -0.05, 0.04, -0.03].map((v, i) => v * (((seed + i) % 3) - 1 || 1));
  const p = k.map((v, i) => { const a = (i / 8) * Math.PI * 2; return [cx + Math.cos(a) * rx * (1 + v), cy + Math.sin(a) * ry * (1 + v)]; });
  let d = `M${((p[0][0] + p[7][0]) / 2).toFixed(1)},${((p[0][1] + p[7][1]) / 2).toFixed(1)}`;
  p.forEach((q, i) => { const n = p[(i + 1) % 8]; d += ` Q${q[0].toFixed(1)},${q[1].toFixed(1)} ${((q[0] + n[0]) / 2).toFixed(1)},${((q[1] + n[1]) / 2).toFixed(1)}`; });
  return d + ' Z';
}
function pick(id, focusEditor) {
  part = id;
  ui.spots.forEach(s => { const on = s.id === id; s.g.setAttribute('aria-checked', on); s.g.tabIndex = on ? 0 : -1; s.g.classList.toggle('on', on); });
  editor();
  spotTags();
  if (focusEditor && innerWidth < 760) ui.edit.scrollIntoView({ block: 'nearest', behavior: reduced.matches ? 'auto' : 'smooth' });
}
function spotTags() {
  ui.spots.forEach(s => {
    s.tag.textContent = s.id === part ? 'editing' : s.id === 'friend' && !state.friend ? 'not over now' : s.id === 'mix' && !at('settings.mix_helper') ? 'limiter only' : '';
    s.g.classList.toggle('away', s.id === 'friend' && !state.friend);
  });
}

/* ---- the editor: only the picked part's controls; the FM-1's own words beside them ---- */
function editor() {
  const p = PARTS.find(x => x.id === part);
  const kids = [];
  if (p.id === 'pet') { const e = envelope.build(); if (e) kids.push(e); }
  const cs = p.keys.filter(k => p.id !== 'pet' || !ENV.includes(k)).map(byKey).filter(Boolean);
  ui.editTitle.textContent = p.name;
  ui.editAbout.textContent = p.id === 'pet' && state.hatched ? `${nice(state.name)}: ${p.about}` : p.about;
  const away = p.id === 'friend' && !state.friend;
  const grid = $('div', { className: 'obc-grid' }, ...(away ? [$('p', { className: 'obc-dim' }, 'No friend is over right now, so these do nothing. Press ARP on the FM-1 to ring one.')] : cs.map(c => control(c, { tag: '-e' }))));
  ui.editBody.replaceChildren(...kids, grid);
  spec.forEach(paint); shown(); lock();
}
function shown() {                                              /* controls that do nothing now, hidden */
  const helper = at('settings.mix_helper');
  root.querySelectorAll('.obc-c').forEach(r => { r.hidden = HELPER_ONLY.test(r.dataset.key) && helper === 0 && !r.closest('.obc-all'); });
  if (ui.spots) spotTags();
}

/* ---- the page ---- */
function shell() {
  ui.status = $('p', { id: 'obc-status', role: 'status', 'aria-live': 'polite' });
  ui.connect = $('button', { type: 'button', className: 'obc-primary', onclick: connect }, 'Connect');
  ui.voice = $('select', { id: 'obc-voice' });
  ui.voice.onchange = () => { const c = byKey(PICKER); if (c) change(c, +ui.voice.value); };
  const btn = (label, icon, f, extra = {}) => $('button', { type: 'button', onclick: f, ...extra }, $('span', { 'aria-hidden': 'true', className: 'obc-ico' }, icon), $('span', { className: 'obc-bl' }, label));
  ui.play = btn('Sing', '♪', async () => { if (!live) return; try { await ob.button(B_PLAY, 1); setTimeout(() => ob.button(B_PLAY, 0).catch(() => {}), 90); } catch (e) { lost(e); } }, { title: 'PLAY: a strike of inspiration' });
  ui.undo = btn('Undo', '↶', undoOne, { title: 'Undo the last change' });
  ui.compare = btn('Compare', '⇄', compare, { 'aria-pressed': 'false', title: 'Hear the saved sound, then your edits again' });
  ui.save = btn('Save', '✓', save, { title: 'Keep what you changed on the FM-1' });
  ui.panic = btn('All notes off', '■', async () => { if (!live) return; try { await ob.panic(); say('All notes off.'); } catch (e) { lost(e); } });
  ui.gear = btn('Settings', '⚙', () => { ui.settings.showModal(); }, { 'aria-haspopup': 'dialog' });
  ui.views = $('div', { className: 'obc-views', role: 'tablist', 'aria-label': 'View' },
    ...[['main', 'One screen'], ['all', 'All controls']].map(([v, t]) => { const b = $('button', { type: 'button', role: 'tab', 'aria-selected': String(v === view), 'data-view': v }, t); b.onclick = () => setView(v); return b; }));
  ui.where = $('p', { className: 'obc-where' });
  ui.main = $('section', { className: 'obc-main', 'aria-label': 'Main controls' });
  ui.editTitle = $('h2', { id: 'obc-edit-h' });
  ui.editAbout = $('p', { className: 'obc-about' });
  ui.saysTop = $('b', {});
  ui.saysText = $('span', {});
  ui.editBody = $('div', { className: 'obc-editbody' });
  ui.edit = $('section', { className: 'obc-edit', 'aria-labelledby': 'obc-edit-h' }, $('div', { className: 'obc-edithead' }, ui.editTitle, ui.editAbout),
    $('aside', { className: 'obc-says', 'aria-live': 'polite', 'aria-label': 'What the FM-1 says' }, ui.saysTop, ui.saysText), ui.editBody);
  ui.picture = $('section', { className: 'obc-picbox', 'aria-label': 'Parts of the sound' }, picture());
  ui.one = $('div', { className: 'obc-one', role: 'tabpanel' }, ui.main, $('div', { className: 'obc-work' }, ui.picture, ui.edit));
  ui.all = $('div', { className: 'obc-all', role: 'tabpanel', hidden: true });
  ui.setBody = $('div', { className: 'obc-grid' });
  ui.settings = $('dialog', { className: 'obc-settings', 'aria-labelledby': 'obc-set-h' },
    $('div', { className: 'obc-edithead' }, $('h2', { id: 'obc-set-h' }, 'Settings'), $('button', { type: 'button', className: 'obc-close', onclick: () => ui.settings.close(), 'aria-label': 'Close the settings' }, '✕')),
    $('p', { className: 'obc-dim' }, 'How Ohmblobs behaves, kept apart from its sound. Saved with Save, like the sound.'), ui.setBody);
  root.append(
    $('header', { className: 'obc-bar' },
      $('div', { className: 'obc-row' }, $('h1', {}, $('span', { className: 'obc-brand' }, 'Ohmblobs '), 'Controls'), ui.connect, ui.status, $('span', { className: 'gap' }), ui.views),
      $('div', { className: 'obc-row obc-tools' }, $('span', { className: 'obc-pick' }, $('label', { htmlFor: 'obc-voice', className: 'obc-vl' }, 'Voice'), ui.voice), ui.play, ui.undo, ui.compare, ui.save, ui.panic, ui.gear, ui.where)),
    ui.one, ui.all, ui.settings);
  addEventListener('keydown', e => { if ((e.ctrlKey || e.metaKey) && e.key === 'z' && !e.shiftKey && !root.hidden && !/^(INPUT|SELECT|TEXTAREA)$/.test(document.activeElement?.tagName ?? '') ) { e.preventDefault(); undoOne(); } });
}
function setView(v) {
  view = v;
  ui.views.querySelectorAll('button').forEach(b => b.setAttribute('aria-selected', String(b.dataset.view === v)));
  ui.one.hidden = v !== 'main'; ui.all.hidden = v !== 'all';
  root.classList.toggle('obc-allview', v === 'all');
}
function build() {
  painters.clear();
  const voice = byKey(PICKER);
  ui.voice.replaceChildren(...(voice?.choices ?? []).map((t, n) => $('option', { value: voice.lo + n }, t)));
  if (voice) painters.set(voice, [v => { ui.voice.value = v; }]);
  ui.main.replaceChildren(...MAIN.map(byKey).filter(Boolean).map(c => control(c, { tag: '-m' })));
  ui.setBody.replaceChildren(...spec.filter(c => c.scope === 1 && !SET_EXCLUDE.has(c.key)).map(c => control(c, { tag: '-s' })));
  const placed = new Set();
  const groups = GROUPS.map(([title, f]) => {
    const cs = spec.filter(c => !placed.has(c) && f(c));
    cs.forEach(c => placed.add(c));
    return [title, cs];
  });
  const rest = spec.filter(c => !placed.has(c));                // (a control this page doesn't know yet: still here)
  if (rest.length) groups.push(['Other', rest]);
  ui.all.replaceChildren(...groups.filter(([, cs]) => cs.length).map(([title, cs]) =>
    $('section', { className: 'obc-sec' }, $('h2', {}, title), $('div', { className: 'obc-grid' }, ...cs.map(c => control(c, { tag: '-a' }))))));
  editor();
  pick(part, false);
}
function lock() {
  const egg = !state.hatched;
  root.querySelectorAll('.obc-c input, .obc-c select, .obc-c .obc-seg button').forEach(e => {
    const c = spec.find(x => x.key === e.closest('.obc-c').dataset.key);
    e.disabled = !live || (c && c.scope === 0 && (egg || !!comparing));
  });
  envelope.handles.forEach(h => h.setAttribute('aria-disabled', String(!live || egg || !!comparing)));
  ui.voice.disabled = !live || egg || !!comparing;
  [ui.play, ui.panic].forEach(b => { b.disabled = !live; });
  tools();
  spec.forEach(c => (painters.get(c) || []).forEach(f => f(values[c.i])));
}
function tools() {
  if (!ui.undo) return;
  ui.undo.disabled = !live || !undo.length || !!comparing;
  ui.compare.disabled = !live || !state.hatched;
  ui.compare.setAttribute('aria-pressed', String(!!comparing));
  ui.compare.querySelector('.obc-bl').textContent = comparing ? 'Comparing: saved' : 'Compare';
  const edited = values.some((v, i) => spec[i] && spec[i].scope !== 2 && v !== baseOf(spec[i])) || state.unsaved;
  ui.save.disabled = !live || !!comparing;
  ui.save.classList.toggle('obc-due', live && edited && !comparing);
  ui.save.querySelector('.obc-bl').textContent = live && edited ? 'Save changes' : 'Save';
}
async function says() {
  if (!ob) return;
  const s = await ob.says();
  if (s.top || s.bottom) { ui.saysTop.textContent = nice(s.top); ui.saysText.textContent = s.bottom.toLowerCase().replace(/^./, m => m.toUpperCase()); }
}

/* ---- following the FM-1: what it shows, and any value turned on its own knobs ---- */
async function follow() {
  clearTimeout(timer);
  if (!live) return;
  if (!document.hidden && !root.hidden) {
    try {
      const was = state, st = await ob.state();
      state = st;
      if (st.species !== was.species || st.hatched !== was.hatched) {         // (another species: its knobs' own names)
        spec = await ob.describe(); await ob.read(); values = ob.values.slice();
        for (const c of spec) if (isSound(c) || c.list === 2) words.set(c.key, await ob.texts(c));
        rebase(); build();
        say(st.hatched ? `It’s ${an(nice(st.name))} now: its knobs have their own names.` : 'An egg: its voice comes when it hatches.');
      } else if (st.friend !== was.friend) { editor(); spotTags(); }
      if (was.unsaved && !st.unsaved && !comparing) rebase();                 // (saved on the FM-1 itself)
      ui.where.textContent = [MODES[st.mode] ?? '', st.unsaved ? 'not saved yet' : '', st.sandbox ? 'Sandbox mode' : ''].filter(Boolean).join(' · ');
      if (!waiting.size && !busy && dragging === null && !open) {
        const old = values, now = (await ob.read()).slice();
        if (!waiting.size && !busy && dragging === null && !open) {
          if (now[byKey(PICKER).i] !== old[byKey(PICKER).i]) voiceSeen(now[byKey(PICKER).i]);
          values = now; spec.forEach(c => { if (old[c.i] !== now[c.i]) paint(c); });
        }
        await says();
      }
      tools(); lock();
    } catch (e) { return lost(e); }
  }
  clearTimeout(timer);
  timer = setTimeout(follow, 400);
}

class PortLink {
  constructor(p) { this.p = p; this.onmessage = null; this.hear = e => this.onmessage && this.onmessage(e.data); p.input.addEventListener('midimessage', this.hear); }
  send(b) { this.p.output.send(b); }
  close() { this.p.input.removeEventListener('midimessage', this.hear); }
}
let trying = false, was = false;
async function connect() {
  if (trying || live) return;
  if (!navigator.requestMIDIAccess) return say('This browser can’t reach USB MIDI. Open this page in Chrome or Edge on a computer.', true);
  trying = true; ui.connect.disabled = true; say('Looking for the FM-1…');
  try {
    if (!access) {
      try { access = await navigator.requestMIDIAccess({ sysex: true }); } catch (_) { throw new Error('MIDI wasn’t allowed. Allow it in the site settings, beside the address, and press Connect again.'); }
      access.addEventListener('statechange', changed);
    }
    const found = await askAll(access);
    if (!found.length) throw new Error('No FM-1 found. Plug it in by USB, switch it on, and press Connect again.');
    say('Reading its controls…');
    let why = '';
    ob = null;
    for (const p of found) {
      link = new PortLink(p);
      try { ob = await new Ob(link).open(1500); break; } catch (e) {
        link.close(); ob = null;
        why = /did not answer/.test(e.message) ? `This FM-1 runs ${p.firmware}, which can’t be controlled from here. Install Ohmblobs 0.20 or later.` : e.message;
      }
    }
    if (!ob) throw new Error(why);
    spec = ob.controls; values = ob.values.slice(); state = await ob.state();
    words = new Map(ob.version === SNAP.version && state.species === SNAP.state.species ? Object.entries(SNAP.texts) : []);
    for (const c of spec) if (!c.choices && !words.has(c.key)) words.set(c.key, await ob.texts(c));
    live = true; waiting.clear(); busy = false; comparing = null;
    rebase(); build();
    was = true; ui.connect.hidden = true;
    say(`Connected: Ohmblobs ${ob.version}${state.hatched ? `, ${an(nice(state.name))}` : ', still an egg'}.`);
    follow();
  } catch (e) { say(e.message, true); }
  trying = false; ui.connect.disabled = false;
}
function lost(e) {
  if (!live) return;
  live = false; link.close(); clearTimeout(timer); waiting.clear(); comparing = null; dragging = null; open = null;
  ui.connect.hidden = false; lock();
  say(`The FM-1 is gone${e && !/did not answer/.test(e.message) ? '' : ': it stopped answering'}. Plug it back in, or press Connect.`, true);
}
function changed() {
  if (live && link.p.output.state === 'disconnected') lost(new Error('unplugged'));
  else if (!live && !trying && was && !root.hidden) setTimeout(() => { if (!live) connect(); }, 1500);
}

/* ---- on its own page, or as the installer's second tab ---- */
const tabs = ['install', 'controls'].map(n => document.getElementById(`tab-${n}`));
function tab() {
  const on = !tabs[1] || /^#controls\b/.test(location.hash);
  document.body.classList.toggle('obc-on', on); root.hidden = !on;
  if (tabs[1]) tabs.forEach((t, n) => { const sel = !!n === on; t.setAttribute('aria-selected', sel); t.tabIndex = sel ? 0 : -1; });
  if (on) follow();
  if (on && !live && navigator.permissions) navigator.permissions.query({ name: 'midi', sysex: true }).then(p => { if (p.state === 'granted') connect(); }, () => {});
}
if (tabs[1]) {
  tabs.forEach((t, n) => {
    t.onclick = () => { history.replaceState(null, '', n ? '#controls' : '#install'); tab(); };
    t.onkeydown = e => { if (e.key === 'ArrowRight' || e.key === 'ArrowLeft') { tabs[1 - n].click(); tabs[1 - n].focus(); } };
  });
  addEventListener('hashchange', tab);
}
addEventListener('pagehide', () => { if (live) link.close(); });
shell(); build(); lock();
say(`Not connected. This is a newly hatched ${nice(SNAP.state.name)}, as the firmware inside this page has it.`);
tab();
