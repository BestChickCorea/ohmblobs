#!/usr/bin/env node
// SPDX-License-Identifier: MPL-2.0
// Ohmblobs's assistant: a Model Context Protocol server (stdio, JSON-RPC, one message a line). It knows the pet and its
// manual, says how the pet is doing and what it needs, reads the screen in words, and works the FM-1 with you: every
// control, button, knob and note. It can also check that every control and page works, and that a meal feeds it
// (check_*). The same shape as FM 101's tools/fm101-mcp and Subtract 101's.
//   node server.mjs                    the FM-1 on USB
//   node server.mjs --sim app.wasm     the firmware itself in its place (app/build/emu/app.wasm), a hatched pet
//   node server.mjs --tools            the tools, as JSON
// The messages: web/control/ob.js and app/remote.inc.
import { createInterface } from 'node:readline';
import { readFileSync } from 'node:fs';
import { Ob, BUTTONS, ENCODERS } from '../../web/control/ob.js';

const VERSION = JSON.parse(readFileSync(new URL('./package.json', import.meta.url), 'utf8')).version;
const GUIDE = JSON.parse(readFileSync(new URL('./guide.json', import.meta.url), 'utf8')).sections;
const simAt = process.argv.indexOf('--sim');
const NOTES = ['C', 'C#', 'D', 'D#', 'E', 'F', 'F#', 'G', 'G#', 'A', 'A#', 'B'];
const SCALE = { IONIAN: [0, 2, 4, 5, 7, 9, 11], DORIAN: [0, 2, 3, 5, 7, 9, 10], PHRYGIAN: [0, 1, 3, 5, 7, 8, 10], LYDIAN: [0, 2, 4, 6, 7, 9, 11],
  MIXOLYDIAN: [0, 2, 4, 5, 7, 9, 10], AEOLIAN: [0, 2, 3, 5, 7, 8, 10], LOCRIAN: [0, 1, 3, 5, 6, 8, 10] };
const MODE_NAMES = Object.keys(SCALE);
const FACES = ['content', 'happy', 'delighted', 'listening', 'sad', 'hungry', 'grumpy', 'sleepy', 'surprised', 'bleh (tongue out)'];
const STAGES = ['an egg', 'a baby', 'a teen', 'an adult'];
const PAGE = { HATCH: 0, HOME: 1, FEED: 2, DINER: 3, BOUNCE: 4, HURDLE: 5, TANTRUM: 6, SLEEP: 7, TROPHY: 8, SETTINGS: 9, SOUND: 10, WALK: 11, SANDWICH: 12, CLOCK: 13 };
const PAGE_NAME = ['hatching (pick an egg)', 'home', 'feeding', 'the diner', 'Contour Bounce', 'Interval Hurdles', 'a tantrum', 'asleep',
  'the trophy room', 'the settings', 'your sounds', 'the Walking Path', 'Chord Sandwiches', 'the Town Clock'];

/* ---- the FM-1 ---- */
let ob = null;
const sim = () => (ob && ob.link.run ? ob.link : null);
const wait = ms => (sim() ? (sim().run(ms), Promise.resolve()) : new Promise(r => setTimeout(r, ms)));
async function usbLinks() {
  let midi;
  try { const m = await import('@julusian/midi'); midi = m.default ?? m; } catch (e) { throw new Error(`USB MIDI isn't installed: run "npm install" in tools/ohmblobs-mcp (${e.message}).`); }
  const probe = K => {
    let p;
    try { p = new K(); } catch (e) { throw new Error(`This computer's MIDI system didn't start (${e.message}): on Linux it needs ALSA; on a Mac or Windows, try unplugging the FM-1 and plugging it back in.`); }
    const n = Array.from({ length: p.getPortCount() }, (_, i) => p.getPortName(i)); p.destroy?.(); return n;
  };
  const ins = probe(midi.Input), outs = probe(midi.Output), bare = s => s.replace(/\s+\d+$/, '').toLowerCase();
  const like = s => /ohmblobs/i.test(s) ? 0 : /fm-?1|usb-?midi/i.test(s) ? 1 : 9;
  return ins.map((name, i) => ({ name, i, o: outs.indexOf(name) >= 0 ? outs.indexOf(name) : outs.findIndex(o => bare(o) === bare(name)) }))
    .filter(p => p.o >= 0 && like(p.name) < 9 && !/bluetooth/i.test(p.name)).sort((a, b) => like(a.name) - like(b.name))
    .map(p => () => {
      const input = new midi.Input(), output = new midi.Output();
      const link = { onmessage: null, send: d => output.sendMessage(d), close() { try { input.closePort(); output.closePort(); input.destroy?.(); output.destroy?.(); } catch (_) { /* unplugged */ } } };
      input.ignoreTypes(false, true, true);
      input.on('message', (_, d) => { if (d[0] === 0xF0 && link.onmessage) link.onmessage(d); });
      input.openPort(p.i); output.openPort(p.o);
      return link;
    });
}
async function fm1() {
  if (ob && !ob.lost) { try { await ob.read(); return ob; } catch (_) { /* gone: look again */ } }
  if (ob) { ob.link.close(); ob = null; }
  const links = simAt > 0 ? [(await import('../ob_sim.mjs')).simLink.bind(null, process.argv[simAt + 1], {})] : await usbLinks();
  let why = '';
  for (const make of links) {
    let link = null;
    try { link = make(); const o = await new Ob(link).open(); o.readings = new Map(); ob = o; return ob; } catch (e) { why = e.message; link?.close(); ob = null; }
  }
  throw new Error(links.length ? `An FM-1 is there, but Ohmblobs didn't answer (${why}). It needs Ohmblobs 0.21 or later. On Windows only one program at a time can use its MIDI port, so close the Controls page, the installer and the emulator.`
    : 'No FM-1 running Ohmblobs found on USB. Is it plugged in and switched on?');
}

/* ---- words ---- */
async function words(c) {
  if (c.choices) return c.choices;
  const k = `${c.key} ${c.key.startsWith('sound.') ? (await ob.state()).species : ''}`;   /* (a species' knobs read their own way) */
  if (!ob.readings.has(k)) ob.readings.set(k, await ob.texts(c));
  return ob.readings.get(k);
}
const reads = async (c, v = ob.get(c)) => (await words(c))[v - c.lo] ?? String(v);
const nice = s => s.charAt(0) + s.slice(1).toLowerCase();
/* a value as a person might give it: a stored number, a choice's name, or the words the screen shows ("120 ms", "45%") */
async function valueOf(c, v) {
  if (typeof v === 'number' && Number.isInteger(v)) return v;
  const tidy = t => String(t).toUpperCase().replace(/\s+/g, ''), s = tidy(v), w = await words(c);
  let n = w.findIndex(t => tidy(t) === s);
  if (n < 0 && /^[+-]?\d+$/.test(s)) return +s;
  if (n < 0) {
    const size = t => { const m = tidy(t).match(/^X?([+-]?\d*\.?\d+)(MS|S|KHZ|HZ|DB|%|BPM|ST|:1|)$/); return m ? +m[1] * (m[2] === 'S' || m[2] === 'KHZ' ? 1000 : 1) : NaN; };
    const want = size(s);
    if (!Number.isNaN(want)) n = w.reduce((best, t, i) => (Math.abs(size(t) - want) < Math.abs(size(w[best]) - want) ? i : best), 0);
  }
  if (n < 0) throw new Error(`${c.key}: "${v}" is not one of its values (${c.choices ? c.choices.join(', ') : `${w[0]} to ${w[w.length - 1]}`}).`);
  return c.lo + n;
}
const noteName = n => `${NOTES[n % 12]}${Math.floor(n / 12) - 1}`;
function noteOf(x) {
  if (typeof x === 'number') return x;
  const m = String(x).trim().toUpperCase().match(/^([A-G])([#B]?)(-?\d)$/);
  if (!m) throw new Error(`"${x}" is not a note: a MIDI number (60 is middle C) or a name like C4, F#3, Bb4.`);
  return 12 * (+m[3] + 1) + NOTES.indexOf(m[1]) + (m[2] === '#' ? 1 : m[2] === 'B' ? -1 : 0);
}
const todayScale = p => SCALE[MODE_NAMES[p.mode]].map(i => NOTES[(p.root + i) % 12]).join(' ');
async function petWords() {
  const p = await ob.pet(), st = await ob.state();
  if (!p.hatched || p.page === PAGE.HATCH) return { p, st, text: `Still an egg, on the hatching page: SELECT picks one of four eggs (a species each), PRESETS its voice, and PLAY hatches it.${sim() ? ' (The firmware in the emulator, not an FM-1.)' : ''}` };
  const bar = v => `${'█'.repeat(Math.round(v / 10))}${'░'.repeat(10 - Math.round(v / 10))} ${v}`;
  const needs = [];
  if (p.food < 35) needs.push('it is hungry: press ENV and play eight notes in the mode it craves (feeding is Modal Cooking)');
  if (p.clean < 35) needs.push('it is dusty: sweep KNOB 2 up, or play the static gremlins\' notes to pop them');
  if (p.joy < 40) needs.push('it wants to play: a game (LFO Contour Bounce, REC Interval Hurdles, SEL + LFO Chord Sandwiches), or a jam (SEQ)');
  if (p.metal >= 40) needs.push(`the METAL is setting in (stage ${p.metalStage}): Lydian meals soothe it, and a V-I cadence (hold a dominant chord, then the tonic) cures some of it once a pet-hour`);
  if (p.hour >= 22 || p.hour < 6) needs.push('it\'s night: SAVE tucks it in (and saves)');
  return { p, st, text: [
    `${p.name && p.name !== p.speciesName ? nice(p.name) : 'It'} is ${STAGES[p.stage]} ${nice(p.speciesName)}${p.personaName ? `, grown into ${p.personaName}` : p.leaningName ? `, leaning ${p.leaningName}` : ''}, ${p.ageH} pet-hours old.${sim() ? ' (The firmware in the emulator, not an FM-1.)' : ''}`,
    `It looks ${FACES[p.face] ?? 'content'}. On ${PAGE_NAME[p.page] ?? 'a page'}${p.friend ? `, with a friend over (${['an Algor', 'a Bellows', 'a Spline', 'a Thump'][p.friend - 1]})` : ''}. Pet time ${String(p.hour).padStart(2, '0')}:${String(p.minute).padStart(2, '0')}.`,
    `Food  ${bar(p.food)}`, `Joy   ${bar(p.joy)}`, `Clean ${bar(p.clean)}`, `Metal ${bar(p.metal)} (lower is better)`,
    `Today's key: ${NOTES[p.root]} ${nice(MODE_NAMES[p.mode])} (${todayScale(p)}). Meals today: ${p.meals}. Awards: ${p.awards}.`,
    `The keys play ${noteName(p.lowest)} to ${noteName(p.lowest + p.keys - 1)} (OCT- and OCT+ move them).`,
    needs.length ? `What it needs: ${needs.join('; ')}.` : 'It is doing well: nothing it needs right now.',
    st.unsaved ? 'Changes made from a computer are held until saved (save_changes, or SAVE on the FM-1).' : '',
  ].filter(Boolean).join('\n') };
}

/* ---- hands ---- */
async function press(b, { ms = 80, held } = {}) {
  const B = x => { const i = BUTTONS.indexOf(String(x).toUpperCase()); if (i < 0) throw new Error(`No button "${x}": ${BUTTONS.join(', ')}.`); return i; };
  const bi = B(b), hi = held ? B(held) : -1;
  if (hi >= 0) { await ob.button(hi, 1); await wait(60); }
  await ob.button(bi, 1); await wait(ms); await ob.button(bi, 0); await wait(120);
  if (hi >= 0) { await ob.button(hi, 0); await wait(80); }
}
async function play(notes, ms) {
  const p = await ob.pet();
  for (const n of notes) if (n < p.lowest || n >= p.lowest + p.keys) throw new Error(`${noteName(n)} is off the keys: they play ${noteName(p.lowest)} to ${noteName(p.lowest + p.keys - 1)} now (OCT- and OCT+ move them).`);
  try { for (const n of notes) await ob.note(n, 1); await wait(ms); } finally { for (const n of notes) await ob.note(n, 0); await wait(60); }
}
async function home() {                                           /* back to the cabin, from wherever it is */
  for (let i = 0; i < 4; i++) {
    const p = await ob.pet();
    if (p.page === PAGE.HOME || p.page === PAGE.HATCH) return p;
    if (p.page === PAGE.SLEEP || p.page === PAGE.TANTRUM) { await press('OCT+'); await wait(400); }
    else { await press('HOME'); await wait(300); }
  }
  return ob.pet();
}

/* ---- the checks ---- each gives { text, bad } */
const verdict = bad => (bad.length ? `${bad.length} problem${bad.length > 1 ? 's' : ''}:\n${bad.map(b => `- ${b}`).join('\n')}` : 'No problems.');
async function checkControls(_, say) {
  const bad = [], skipped = [], p = await ob.pet(), st = await ob.state();
  await ob.read();
  const was = ob.controls.map(c => [c, ob.get(c)]);
  let n = 0;
  for (const c of ob.controls) {
    say?.(n++, ob.controls.length, c.key);
    if (c.key.startsWith('friend.') && !p.friend) { skipped.push(`${c.key} (no friend over)`); continue; }
    if (c.scope === 0 && !p.hatched) { skipped.push(`${c.key} (an egg)`); continue; }
    const w = await words(c), span = c.hi - c.lo + 1;
    if (w.length !== span) bad.push(`${c.key}: ${w.length} words for ${span} values`);
    const long = w.filter(t => !t || t.length > 26);
    if (long.length) bad.push(`${c.key}: values with no words or too long for the screen: ${long.slice(0, 3).map(t => `"${t}"`).join(', ')}`);
    for (const [ask, want] of [[c.lo, c.lo], [c.hi, c.hi], [(c.lo + c.hi) >> 1, (c.lo + c.hi) >> 1], [c.lo - 1, c.lo], [c.hi + 1, c.hi]]) {
      const [got] = await ob.set([[c, ask]]);
      if (got !== want) { bad.push(`${c.key}: set to ${ask}, it became ${got} (wanted ${want})`); break; }
    }
    await ob.set([[c, was.find(([x]) => x === c)[1]]]);
  }
  await ob.set(was.filter(([c]) => !(c.key.startsWith('friend.') && !p.friend) && !(c.scope === 0 && !p.hatched)));
  await ob.read();
  const off = was.filter(([c, v]) => ob.get(c) !== v && !(c.key.startsWith('friend.') && !p.friend)).map(([c]) => c.key);
  if (off.length) bad.push(`not put back as it was: ${off.join(', ')}`);
  return { text: `Every control (${ob.controls.length}) to its lowest, highest and middle and one past each end, then back.${skipped.length ? ` Skipped: ${skipped.join(', ')}.` : ''}${st.unsaved ? '' : ' Its values are as before; the FM-1 holds them as changed from a computer until save_changes or 12 s without one.'}`, bad };
}
const PAGES = [['ENV', null, PAGE.FEED, 'feeding'], ['LFO', null, PAGE.BOUNCE, 'Contour Bounce'], ['REC', null, PAGE.HURDLE, 'Interval Hurdles'],
  ['ENV', 'SEL', PAGE.WALK, 'the Walking Path'], ['LFO', 'SEL', PAGE.SANDWICH, 'Chord Sandwiches'], ['REC', 'SEL', PAGE.CLOCK, 'the Town Clock'],
  ['GLO', null, PAGE.SETTINGS, 'the settings'], ['GLO', 'SEL', PAGE.SOUND, 'your sounds'], ['HOME', 'SEL', PAGE.TROPHY, 'the trophy room']];
async function checkPages(_, say) {
  const bad = [], seen = [];
  let p = await home();
  if (p.page !== PAGE.HOME) return { text: 'It isn\'t at home (an egg still? hatch it first).', bad: ['could not get home'] };
  for (const [n, [b, held, want_, name_]] of PAGES.entries()) {
    const diner = b === 'ENV' && !held && p.friend, want = diner ? PAGE.DINER : want_, name = diner ? 'the diner (a friend is over)' : name_;
    say?.(n, PAGES.length, name);
    await press(b, { held }); await wait(500);
    p = await ob.pet();
    const words_ = await ob.screen();
    if (p.page !== want) {
      const why = (await ob.says()).bottom || (await ob.says()).top;
      if (p.page === PAGE.HOME && /NOT YET|LATER|TEEN|ADULT|ONCE|ALREADY|HOUR/i.test(words_)) seen.push(`${name}: not now (${why || words_.slice(0, 60)})`);
      else bad.push(`${held ? `${held} + ` : ''}${b} opened ${PAGE_NAME[p.page]}, not ${name}`);
    } else {
      if (words_.length < 10) bad.push(`${name}: the screen says almost nothing ("${words_}")`);
      seen.push(name);
    }
    p = await home();
    if (p.page !== PAGE.HOME) bad.push(`could not get home from ${name} (on ${PAGE_NAME[p.page]})`);
  }
  return { text: `From home, every page button in turn, and back: ${seen.join(', ')}.`, bad };
}
async function checkFeeding() {
  const bad = [];
  let p = await home();
  if (p.page !== PAGE.HOME) return { text: 'It isn\'t at home.', bad: ['could not get home'] };
  if (p.friend) return { text: 'Not fed: a friend is over, and then ENV opens the diner instead of feeding. Say goodbye with ARP (pressed until no one is over), then run it again.', bad: [] };
  const before = p.food;
  await press('ENV'); await wait(600);
  p = await ob.pet();
  if (p.page !== PAGE.FEED) return { text: 'ENV did not open feeding.', bad: [`ENV opened ${PAGE_NAME[p.page]}`] };
  const scr = await ob.screen(), m = scr.match(/IN (IONIAN|DORIAN|PHRYGIAN|LYDIAN|MIXOLYDIAN|AEOLIAN|LOCRIAN)/);
  if (!m) return { text: `Feeding opened, but no mode was asked for: "${scr}"`, bad: ['no mode in the instruction'] };
  /* eight notes of that mode on today's root, root and fifth among them, within the keys */
  const steps = SCALE[m[1]], base = p.lowest + ((p.root - p.lowest % 12) + 12) % 12;
  const tune = [0, 2, 4, 7, 4, 2, 0, 7].map(d => base + steps[d % 7] + (d >= 7 ? 12 : 0));
  for (const n of tune) { await play([n], 160); await wait(60); }
  await wait(900);
  p = await ob.pet();
  const said = await ob.says();
  if (p.page !== PAGE.HOME) bad.push(`after eight notes it is still on ${PAGE_NAME[p.page]}`);
  if (p.food <= before && p.meals <= 3) bad.push(`food did not rise (${before} → ${p.food})`);
  if (said.top !== 'YUM!' && !/^AWARD/.test(said.top) && p.meals <= 3) bad.push(`it said "${said.top} ${said.bottom}", not YUM! (all eight notes were in ${m[1]})`);   /* (an award's caption can take its place) */
  if (p.face !== 2 && p.meals <= 3) bad.push(`after a good meal it looks ${FACES[p.face]}, not delighted`);
  return { text: `Fed it a meal in ${nice(m[1])} on ${NOTES[p.root]} (${tune.map(noteName).join(' ')}): food ${before} → ${p.food}, "${said.top} ${said.bottom}", it looks ${FACES[p.face]}. (That was a real meal: one of today's three.)`, bad };
}
async function report(f, args, say) { const r = await f(args, say); return `${r.text}\n${verdict(r.bad)}`; }
async function checkEverything(args, say) {
  const parts = [];
  for (const [name, f] of [['Controls', checkControls], ['Pages', checkPages], ['Feeding', checkFeeding]]) {
    try { const r = await f(args, say); parts.push(`${name}: ${r.text}\n${verdict(r.bad)}`); } catch (e) { parts.push(`${name}: could not finish: ${e.message}`); }
  }
  return parts.join('\n\n');
}

/* ---- the tools ---- */
const guideTopics = GUIDE.map(s => s.id);
const TOOLS = [
  { name: 'pet_status', title: 'How the pet is doing', read: true, description: 'Its species, age and stage, its face, food, joy, cleanliness and METAL, what it needs and how to give it that, today\'s key and mode with its notes, the page and any friend over.', props: {}, run: async () => (await petWords()).text },
  { name: 'read_screen', title: 'Read the screen', read: true, description: 'What the FM-1\'s screen shows, in words: the page, the caption, the instruction under it, and how it\'s doing.', props: {}, run: () => ob.screen() },
  { name: 'care_guide', title: 'The manual', read: true, description: `A section of Ohmblobs's manual in plain text: how to hatch, feed, clean, play, jam, chords, calling birds, friends, growing up, curing METAL, settings, sounds, awards, the panel, the Controls page. Topics: ${guideTopics.join(', ')}. With no topic: the list, with titles.`,
    props: { topic: { type: 'string', enum: guideTopics } },
    run: async ({ topic }) => { if (!topic) return GUIDE.map(s => `${s.id}: ${s.title}`).join('\n'); const s = GUIDE.find(x => x.id === topic); return `${s.title}\n\n${s.text}`; } },
  { name: 'list_parameters', title: 'Every control', read: true, description: 'Every control by name, with its range in words and its value now. Sound controls (scope "sound") are kept by save_changes; settings are kept the same way; tempo and mutation are live and never kept. search narrows it.', props: { search: { type: 'string' } },
    async run({ search }) {
      const st = await ob.state(), out = [];
      for (const c of ob.controls) {
        if (search && !`${c.key} ${c.label}`.toLowerCase().includes(search.toLowerCase())) continue;
        const w = await words(c);
        out.push(`${c.key} (${nice(c.label)}, ${['sound', 'setting', 'live'][c.scope]}): ${await reads(c)}  [${w[0]} … ${w[w.length - 1]}]${c.key.startsWith('friend.') && !st.friend ? ' (no friend over: does nothing now)' : ''}`);
      }
      return out.join('\n') || `No control matches "${search}".`;
    } },
  { name: 'describe_sound', title: 'The sound now', read: true, description: 'The pet\'s voice (its species, the Preset DNA, its envelope and knobs in real units), your keys, the mix and the echo, in words.', props: {},
    async run() {
      const st = await ob.state(), get = async k => { const c = ob.byKey.get(k); return c ? `${nice(c.label)} ${await reads(c)}` : ''; };
      const group = async keys => (await Promise.all(keys.map(get))).filter(Boolean).join(', ');
      return [`The pet: ${st.hatched ? nice(st.name) : 'an egg'}, voice ${await reads(ob.control('voice'))}.`,
        `Envelope: ${await group(['sound.attack', 'sound.decay', 'sound.sustain', 'sound.release'])}.`,
        `Its knobs: ${await group(['sound.p1', 'sound.p2', 'sound.p3', 'sound.p4', 'sound.vibrato', 'sound.level', 'pitch'])}.`,
        `Your keys: ${await group(['keys.instrument', 'tone'])}.`, `Tempo and mutation: ${await group(['tempo', 'mutation'])}.`,
        `The mix: ${await group(['settings.mix_helper', 'mix.evener', 'mix.threshold', 'mix.ratio', 'mix.soft_top', 'mix.ceiling'])}. Echo: ${await reads(ob.control('echo'))}.`].join('\n');
    } },
  { name: 'set_parameters', title: 'Change controls', description: 'Sets controls by name (list_parameters has them), several at once, in order; the FM-1\'s screen shows each. A value can be the words the screen shows ("120 ms", "45%", "+3.0 dB", "120 BPM"), a choice\'s name, or the stored number. Only when the person asks. What it changes is held, not saved, until save_changes.',
    props: { values: { type: 'object', additionalProperties: { type: ['number', 'string'] }, description: 'control name → value' } }, need: ['values'],
    async run({ values }) {
      const list = [];
      for (const [k, v] of Object.entries(values)) { const c = ob.control(k); list.push([c, await valueOf(c, v)]); }
      const got = await ob.set(list), out = [];
      for (const [n, [c, v]] of list.entries()) out.push(`${c.key}: ${await reads(c, got[n])}${got[n] !== v ? ` (asked ${await reads(c, Math.max(c.lo, Math.min(c.hi, v)))}: ${c.key.startsWith('friend.') ? 'no friend is over' : c.scope === 0 ? 'still an egg, or at its end' : 'at its end'})` : ''}`);
      return `${out.join('\n')}\nHeld until save_changes.`;
    } },
  { name: 'press_button', title: 'Press a button', description: `Presses a button as a finger would. with: another held meanwhile (SEL + ENV: the Walking Path, SEL + GLO: your sounds, SEL + HOME: the trophy room). From home: ENV feeds, LFO and REC are games, ARP rings a friend, SEQ jams, PLAY makes it sing, GLO is the settings, SAVE tucks it in (and saves). Buttons: ${BUTTONS.join(', ')}.`,
    props: { button: { type: 'string', enum: BUTTONS }, with: { type: 'string', enum: BUTTONS } }, need: ['button'],
    async run(a) { await press(a.button, { held: a.with }); await wait(300); return `Pressed ${a.with ? `${a.with} + ` : ''}${a.button}. The screen: ${await ob.screen()}`; } },
  { name: 'turn_knob', title: 'Turn a knob', description: `Turns a knob by clicks, + is clockwise; with: a button held (SEL + a knob changes the sound; a knob alone changes how things look). Knobs: ${ENCODERS.join(', ')} (K1 to K4 under the screen).`,
    props: { knob: { type: 'string', enum: ENCODERS }, clicks: { type: 'integer', minimum: -40, maximum: 40 }, with: { type: 'string', enum: BUTTONS } }, need: ['knob', 'clicks'],
    async run(a) {
      if (a.with) { await ob.button(a.with, 1); await wait(60); }
      await ob.turn(a.knob, a.clicks); await wait(200);
      if (a.with) { await ob.button(a.with, 0); await wait(60); }
      const s = await ob.says();
      return `Turned ${a.with ? `${a.with} + ` : ''}${a.knob} ${a.clicks > 0 ? '+' : ''}${a.clicks}.${s.top ? ` It says: ${s.top}${s.bottom ? `: ${s.bottom}` : ''}.` : ''}`;
    } },
  { name: 'play_notes', title: 'Play notes', description: 'Plays notes on the FM-1\'s keys, together (a chord) or one after another, as fingers would: MIDI numbers (60 is middle C) or names (C4, F#3). The pet hears them as you playing. You can\'t hear the FM-1: ask the person what they heard.',
    props: { notes: { type: 'array', items: { type: ['number', 'string'] }, minItems: 1, maxItems: 32 }, together: { type: 'boolean' }, ms: { type: 'integer', minimum: 40, maximum: 4000 } }, need: ['notes'],
    async run({ notes, together = false, ms = 300 }) {
      const ns = notes.map(noteOf);
      if (together) await play(ns, ms); else for (const n of ns) { await play([n], ms); await wait(40); }
      const s = await ob.says();
      return `Played ${ns.map(noteName).join(together ? '+' : ' ')}.${s.top ? ` It says: ${s.top}${s.bottom ? `: ${s.bottom}` : ''}.` : ''}`;
    } },
  { name: 'save_changes', title: 'Save', destroy: true, description: 'Keeps what was changed from a computer (and the pet as it is) on the FM-1 now: the automatic saves wait for this. Only when the person asks.', props: {},
    async run() { await ob.save(); return 'Saved on the FM-1.'; } },
  { name: 'panic', title: 'Silence', description: 'Stops every note at once, and lets go of any key or button held from here.', props: {}, async run() { await ob.panic(); return 'Silent.'; } },
  { name: 'check_controls', title: 'Check that every control works', description: 'Sets every control to its lowest, highest and middle and one past each end, checks it takes each and stops at its ends and that every value has words that fit the screen, then puts each back. Changes nothing for good. About a minute on an FM-1.', props: {}, run: (a, s) => report(checkControls, a, s) },
  { name: 'check_pages', title: 'Check that every page opens', description: 'From home, presses each page\'s button (feeding, the games, the Walking Path, Chord Sandwiches, the Town Clock, the settings, your sounds, the trophy room), checks the page opens with words on its screen, and goes home again. A game left at once counts as no game played.', props: {}, run: (a, s) => report(checkPages, a, s) },
  { name: 'check_feeding', title: 'Check that a meal feeds it', description: 'Opens feeding, plays eight notes in the mode it craves, and checks that food rises, it says YUM! and it looks delighted. That is a real meal, one of today\'s three: say so first.', props: {}, run: (a, s) => report(checkFeeding, a, s) },
  { name: 'check_everything', title: 'Check that everything works', description: 'check_controls, check_pages and check_feeding one after another (so it feeds it a meal: say so first). A few minutes on an FM-1: if it is moved to the background, wait for its result rather than starting it again.', props: {}, run: checkEverything },
];
const toolList = () => TOOLS.map(t => ({ name: t.name, title: t.title, description: t.description,
  inputSchema: { type: 'object', properties: t.props, ...(t.need ? { required: t.need } : {}), additionalProperties: false },
  annotations: { title: t.title, readOnlyHint: !!t.read, destructiveHint: !!t.destroy, openWorldHint: false } }));

/* ---- JSON-RPC ---- */
const INSTRUCTIONS = `Ohmblobs is a musical virtual pet that lives in an M-VAVE FM-1 plugged in over USB: a little synth creature you care for by playing music, which quietly trains your ear. You are its assistant.
Start with pet_status: how it is doing and what it needs, with how to give it that. care_guide has the manual by topic (feeding is Modal Cooking, cleaning pops static gremlins, games train intervals and contour, chords cure METAL). read_screen says what the FM-1 shows. Encourage the person to play it themselves: say which button and which notes, and let them. Play notes or press buttons for them only when they ask, and save only when they ask (save_changes).
You can't hear the FM-1: say what to listen for and ask what they heard. Keep it playful and short, one idea at a time; the pet is whimsical, so can you be.
If they want to know it all works, check_everything checks every control and page and feeds it a meal: say so first. A check can take a minute or two; wait for its result rather than starting it again.`;
const out = m => process.stdout.write(JSON.stringify({ jsonrpc: '2.0', ...m }) + '\n');
let chain = Promise.resolve();
async function call(id, { name, arguments: args = {}, _meta }) {
  const t = TOOLS.find(x => x.name === name), token = _meta?.progressToken;
  if (!t) return out({ id, error: { code: -32602, message: `No tool "${name}"` } });
  let sent = 0;
  const say = token === undefined ? undefined : (i, of, message) => { if (Date.now() - sent > 1000) { sent = Date.now(); out({ method: 'notifications/progress', params: { progressToken: token, progress: ++say.n, message: `${message} (${i + 1} of ${of})` } }); } };
  if (say) say.n = 0;
  try {
    for (const k of t.need || []) if (args[k] === undefined) throw new Error(`"${k}" is missing.`);
    if (t.name !== 'care_guide') await fm1();
    out({ id, result: { content: [{ type: 'text', text: await t.run(args, say) }] } });
  } catch (e) { out({ id, result: { content: [{ type: 'text', text: e.message }], isError: true } }); }
}
function serve() {
  createInterface({ input: process.stdin }).on('line', s => {
    if (!s.trim()) return;
    let m; try { m = JSON.parse(s); } catch (_) { return out({ id: null, error: { code: -32700, message: 'Not JSON' } }); }
    if (m.id === undefined) return;                            /* (a notification) */
    if (m.method === 'initialize') return out({ id: m.id, result: { protocolVersion: m.params?.protocolVersion ?? '2025-06-18', capabilities: { tools: {} }, serverInfo: { name: 'ohmblobs', title: 'Ohmblobs', version: VERSION }, instructions: INSTRUCTIONS } });
    if (m.method === 'ping') return out({ id: m.id, result: {} });
    if (m.method === 'tools/list') return out({ id: m.id, result: { tools: toolList() } });
    if (m.method === 'tools/call') { chain = chain.then(() => call(m.id, m.params || {})); return; }   /* one at a time: it is one pet */
    out({ id: m.id, error: { code: -32601, message: `No method ${m.method}` } });
  }).on('close', () => chain.then(() => { if (ob) ob.link.close(); process.exit(0); }));
}
if (!process.argv.includes('--tools')) serve(); else console.log(JSON.stringify(toolList()));
