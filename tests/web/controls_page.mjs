// SPDX-License-Identifier: MPL-2.0
// The Controls page against the firmware itself: Chrome's Web MIDI is stood in for by the emulator's app.wasm
// (tools/ob_sim.mjs), so the page talks to Ohmblobs as it would to an FM-1 over USB. (FM 101's tests/web/controls_page.mjs.)
//   node tests/web/controls_page.mjs "Ohmblobs Controls.html" app/build/emu/app.wasm [SHOTS_DIR]
import puppeteer from 'puppeteer-core';
import { resolve } from 'node:path';
import { simLink } from '../../tools/ob_sim.mjs';

const [page_, wasm, shots] = process.argv.slice(2);
const link = simLink(resolve(wasm), { live: true });
let fails = 0;
const check = (ok, what) => { console.log(`  ${ok ? 'ok  ' : 'FAIL'} ${what}`); if (!ok) fails++; };
const sleep = ms => new Promise(r => setTimeout(r, ms));
const b = await puppeteer.launch({ executablePath: process.env.CHROME || '/usr/bin/google-chrome', args: ['--no-sandbox'] });
const p = await b.newPage();
await p.setViewport({ width: 1440, height: 800 });
const errs = [], sets = [];
p.on('pageerror', e => errs.push(e.message));
p.on('console', m => { if (m.type() === 'error') errs.push(m.text()); });
p.on('dialog', d => d.accept());
const SPEC = (await import('../../web/control/controls.json', { with: { type: 'json' } })).default.controls;
const idx = k => SPEC.find(c => c.key === k).i;
/* what the page sends: each SET's [control, value] pairs, decoded */
await p.exposeFunction('__toFM1', bytes => {
  if (bytes[1] === 0x7D && bytes[2] === 0x4F && bytes[3] === 0x42 && bytes[4] === 4) {
    const pairs = [];
    for (let i = 5; i + 4 < bytes.length; i += 4) pairs.push([(bytes[i] << 7) | bytes[i + 1], ((bytes[i + 2] << 7) | bytes[i + 3]) - 8192]);
    sets.push(pairs);
  }
  link.send(bytes);
});
link.onmessage = f => p.evaluate(d => window.__fromFM1(d), Array.from(f)).catch(() => {});
await p.evaluateOnNewDocument(() => {
  // one FM-1, its frames to and from the emulator's firmware (the screen reader's HELLO is the platform's on a real
  // FM-1, so it is answered here)
  const ears = new Set(), hear = d => ears.forEach(f => f({ data: new Uint8Array(d) }));
  window.__fromFM1 = hear;
  const input = { name: 'FM-1', id: 'in', state: 'connected', open: async () => {}, addEventListener: (t, f) => ears.add(f), removeEventListener: (t, f) => ears.delete(f) };
  const output = { name: 'FM-1', id: 'out', state: 'connected', open: async () => {},
    send: d => { d = Array.from(d); if (d[1] === 0x7D && d[2] === 0x53 && d[3] === 0x52) { if (d[4] === 1) setTimeout(() => hear([0xF0, 0x7D, 0x53, 0x52, 1, 1, ...[...'OHMBLOBS'].map(c => c.charCodeAt(0)), 0, 0xF7]), 5); } else window.__toFM1(d); } };
  const access = { inputs: new Map([['in', input]]), outputs: new Map([['out', output]]), addEventListener() {}, sysexEnabled: true };
  navigator.requestMIDIAccess = async () => access;
});
const text = q => p.$eval(q, e => e.textContent);
const lastSet = k => { for (let n = sets.length - 1; n >= 0; n--) { const f = sets[n].filter(([i]) => i === idx(k)); if (f.length) return f.at(-1)[1]; } return undefined; };
const shown = (q, k) => p.$$eval(`${q} .obc-c[data-key="${k}"]`, rs => rs.some(r => !r.hidden && r.offsetParent !== null));
const words = (q, k) => p.$eval(`${q} .obc-c[data-key="${k}"]`, r => (r.querySelector('output') ? r.querySelector('output').textContent : r.querySelector('select') ? r.querySelector('select').selectedOptions[0].textContent : r.querySelector('[aria-checked="true"]')?.textContent));
const value = (q, k) => p.$eval(`${q} .obc-c[data-key="${k}"]`, r => +(r.querySelector('input,select')?.value ?? -1));
async function drag(q, k, to) {                 // a slider dragged by the mouse, from where it is to `to` (0 .. 1)
  const r = await p.$(`${q} .obc-c[data-key="${k}"] input[type=range]`);
  const box = await r.boundingBox(), y = box.y + box.height / 2;
  const v = await r.evaluate(e => (e.value - e.min) / (e.max - e.min));
  await p.mouse.move(box.x + 8 + v * (box.width - 16), y); await p.mouse.down();
  for (let s = 1; s <= 6; s++) { await p.mouse.move(box.x + 8 + (v + (to - v) * s / 6) * (box.width - 16), y); await sleep(40); }
  await p.mouse.up(); await sleep(500);
}
const shot = async n => { if (shots) await p.screenshot({ path: `${shots}/${n}.png` }); };
const part = async id => { await p.click(`.obc-spot[data-part="${id}"]`); await sleep(150); };

await p.goto('file://' + resolve(page_));
await sleep(600);
/* before an FM-1: the firmware inside the page, every control there, waiting */
const n = SPEC.length;
await p.click('.obc-views [data-view="all"]'); await sleep(100);
check(await p.$$eval('.obc-all .obc-c', r => r.length) === n, `All controls shows every one of the ${n} controls`);
check(await p.$$eval('.obc-all input, .obc-all select, .obc-all .obc-seg button', e => e.every(x => x.disabled)), '... and they wait for an FM-1');
await p.click('.obc-views [data-view="main"]'); await sleep(100);
/* every control on the one screen too: the main row, a part's editor, or the settings */
const reach = new Set(await p.$$eval('.obc-main .obc-c', r => r.map(x => x.dataset.key)));
for (const id of ['pet', 'keys', 'friend', 'outside', 'mix', 'echo']) { await part(id); (await p.$$eval('.obc-edit .obc-c', r => r.map(x => x.dataset.key))).forEach(k => reach.add(k)); }
(await p.$$eval('.obc-settings .obc-c', r => r.map(x => x.dataset.key))).forEach(k => reach.add(k));
['sound.attack', 'sound.decay', 'sound.sustain', 'sound.release', 'voice', 'friend.pitch', 'friend.colour'].forEach(k => reach.add(k));   // (the envelope, the picker; the friend's while one is over)
const missing = SPEC.filter(c => !reach.has(c.key)).map(c => c.key);
check(!missing.length, `every control is on the one screen as well${missing.length ? `: missing ${missing}` : ''}`);
await part('pet');
check(await p.evaluate(() => document.documentElement.scrollHeight) <= 800, `1440 x 800: no page scrolling (${await p.evaluate(() => document.documentElement.scrollHeight)} px)`);
await shot('offline-1440');

/* connected */
await p.click('.obc-primary');
await p.waitForFunction(() => /Connected/.test(document.getElementById('obc-status').textContent), { timeout: 15000 }).catch(() => {});
check(/^Connected: Ohmblobs /.test(await text('#obc-status')), `it connects to the firmware (${await text('#obc-status')})`);
await sleep(500);

/* a drag sends the right value, and is one step of Undo */
const tone0 = await value('.obc-main', 'tone');
await drag('.obc-main', 'tone', 0.9);
const tone1 = await value('.obc-main', 'tone');
check(tone1 > 100 && lastSet('tone') === tone1, `dragging Your tone sends it (${tone0} -> ${tone1}, sent ${lastSet('tone')})`);
check(/^\d+%$/.test(await words('.obc-main', 'tone')), `... and it reads as the FM-1 writes it (${await words('.obc-main', 'tone')})`);
await sleep(600);
check(/Your tone/i.test(await text('.obc-says')), `the FM-1's own words show beside the editor ("${(await text('.obc-says')).trim()}")`);
check(/not saved yet/.test(await text('.obc-where')), 'the page says it is not saved yet');
await p.click('.obc-tools button[title^="Undo"]'); await sleep(600);
check(await value('.obc-main', 'tone') === tone0 && lastSet('tone') === tone0, `Undo takes the whole drag back in one step (${await value('.obc-main', 'tone')})`);

/* the envelope: dragged, and by the keys */
const a0 = lastSet('sound.attack');
const h = await p.$('.obc-env-h'); const hb = await h.boundingBox();
await p.mouse.move(hb.x + hb.width / 2, hb.y + hb.height / 2); await p.mouse.down();
for (let s = 1; s <= 5; s++) { await p.mouse.move(hb.x + hb.width / 2 + s * 14, hb.y + hb.height / 2); await sleep(40); }
await p.mouse.up(); await sleep(500);
const a1 = lastSet('sound.attack');
check(a1 !== undefined && a1 !== a0 && a1 > 10, `dragging the envelope's attack handle sends a longer attack (${a1})`);
await p.$eval('.obc-env-h:nth-of-type(2)', e => e.focus());
const s0 = await p.$eval('.obc-env-h:nth-of-type(2)', e => e.getAttribute('aria-valuetext'));
await p.keyboard.press('ArrowUp'); await p.keyboard.press('ArrowUp'); await sleep(500);
check(lastSet('sound.sustain') === 2 && await p.$eval('.obc-env-h:nth-of-type(2)', e => e.getAttribute('aria-valuetext')) !== s0, `the decay handle's Up arrow raises the sustain, read out (${await p.$eval('.obc-env-h:nth-of-type(2)', e => e.getAttribute('aria-valuetext'))})`);
check((await text('.obc-env-vals')).includes('Sustain'), 'the envelope shows its exact values');

/* reset: a double-click, or the button beside it */
await p.click('.obc-edit .obc-c[data-key="sound.p1"]', { count: 2 });
const p1base = await value('.obc-edit', 'sound.p1');
await drag('.obc-edit', 'sound.p1', 0.1);
check(await value('.obc-edit', 'sound.p1') !== p1base && await p.$eval('.obc-edit .obc-c[data-key="sound.p1"]', r => r.classList.contains('obc-changed')), 'a changed control says so (in words: "changed")');
await p.$eval('.obc-edit .obc-c[data-key="sound.p1"] label', e => e.dispatchEvent(new MouseEvent('dblclick', { bubbles: true })));
await sleep(500);
check(await value('.obc-edit', 'sound.p1') === p1base && lastSet('sound.p1') === p1base, `a double-click puts it back as it was saved (${p1base})`);
await drag('.obc-edit', 'sound.p1', 0.1);
await p.click('.obc-edit .obc-c[data-key="sound.p1"] .obc-reset'); await sleep(500);
check(await value('.obc-edit', 'sound.p1') === p1base, '... and so does its reset button');

/* compare: the saved sound, then the edits again */
await drag('.obc-edit', 'sound.p2', 0.95);
const edited = await value('.obc-edit', 'sound.p2');
await p.click('.obc-tools button[title^="Hear the saved"]'); await sleep(900);
const cmp = await value('.obc-edit', 'sound.p2');
check(cmp !== edited && await p.$eval('.obc-tools button[aria-pressed]', e => e.getAttribute('aria-pressed')) === 'true', `Compare plays the saved sound (${edited} -> ${cmp}), and says it is comparing`);
check(await p.$eval('.obc-edit .obc-c[data-key="sound.p2"] input', e => e.disabled), '... with the sound locked while it compares');
await p.click('.obc-tools button[title^="Hear the saved"]'); await sleep(900);
check(await value('.obc-edit', 'sound.p2') === edited, `... and Compare again brings the edits back (${await value('.obc-edit', 'sound.p2')})`);

/* changes made on the FM-1's own knobs show here */
const before = await value('.obc-main', 'tone');
link.turn(1, 3, true);                          // SEL + ALGORITHM: your tone, three clicks
await sleep(1200);
check(await value('.obc-main', 'tone') === before + 12, `a knob turned on the FM-1 shows on the page (${before} -> ${await value('.obc-main', 'tone')})`);

/* controls that do nothing now are hidden: the mix helper off leaves the limiter's two */
await part('mix');
check(await shown('.obc-edit', 'mix.threshold'), 'The Mix shows the compressor while the helper is on');
await p.click('.obc-edit .obc-c[data-key="settings.mix_helper"] [role=radio]:first-child'); await sleep(600);
check(!await shown('.obc-edit', 'mix.threshold') && await shown('.obc-edit', 'mix.ceiling'), '... and only the limiter when it is off');
await p.click('.obc-edit .obc-c[data-key="settings.mix_helper"] [role=radio]:last-child'); await sleep(400);
await part('friend');
check(/No friend is over/.test(await text('.obc-edit')), 'a friend’s controls wait for a friend');

/* the picture by the keys */
await p.$eval('.obc-spot[data-part="friend"]', e => e.focus());
await p.keyboard.press('ArrowDown'); await sleep(200);
check(await p.$eval('.obc-spot[data-part="keys"]', e => e.getAttribute('aria-checked')) === 'true' && (await text('#obc-edit-h')) === 'Your keys', 'the picture is a menu for the arrow keys too');
check(await p.$eval('.obc-spot[aria-checked="true"]', e => e.classList.contains('on')), 'the part being edited is marked (outline, arrow, "editing")');

/* settings behind the gear */
await p.click('.obc-tools button[aria-haspopup]'); await sleep(200);
check(await p.$eval('.obc-settings', d => d.open) && await shown('.obc-settings', 'settings.calm_motion'), 'Settings open behind the gear');
await p.keyboard.press('Escape'); await sleep(100);

/* save */
await p.click('.obc-tools button[title^="Keep"]'); await sleep(900);
check(/Saved/.test(await text('#obc-status')) && !/not saved/.test(await text('.obc-where')), 'Save keeps it on the FM-1');
check(link.writes() > 0, `... written to its flash (${link.writes()} writes)`);
await part('pet'); await sleep(300);
await shot('connected-1440');
await p.click('.obc-views [data-view="all"]'); await sleep(200); await p.evaluate(() => scrollTo(0, 0));
await shot('all-controls-1440');
await p.click('.obc-views [data-view="main"]'); await sleep(200);

/* a phone */
await p.setViewport({ width: 390, height: 750 });
await part('pet'); await p.evaluate(() => scrollTo(0, 0)); await sleep(300);
check(await p.evaluate(() => document.documentElement.scrollWidth) <= 390, 'a 390 px phone: no sideways scrolling');
check(await p.$eval('.obc-edit', e => e.getBoundingClientRect().top) < 750, `... the main controls, the picture and the editor's start on the first screen (editor at ${Math.round(await p.$eval('.obc-edit', e => e.getBoundingClientRect().top))} px)`);
const small = await p.$$eval('#obc button:not(.obc-reset), #obc select, #obc input[type=range]', es => es.filter(e => e.offsetParent && e.getBoundingClientRect().height < 43.5).map(e => e.textContent || e.id));
check(!small.length, `touch targets are at least 44 px tall${small.length ? `: ${small.slice(0, 5)}` : ''}`);
await shot('connected-390');
check(!errs.length, `no errors on the page${errs.length ? `: ${errs.slice(0, 3).join(' | ')}` : ''}`);
await b.close(); link.close();
console.log(fails ? `controls page: ${fails} FAILED` : 'controls page: all ok');
process.exit(fails ? 1 : 0);
