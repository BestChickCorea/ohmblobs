// SPDX-License-Identifier: MPL-2.0
// Every tool of the assistant, over the real protocol (JSON-RPC on stdio), against the firmware itself (the emulator's
// app.wasm). It fails if a tool goes untested.   node tools/ohmblobs-mcp/test_mcp.mjs app/build/emu/app.wasm
import { spawn, execFileSync } from 'node:child_process';
import { fileURLToPath } from 'node:url';
import { resolve } from 'node:path';

const here = fileURLToPath(new URL('.', import.meta.url)), wasm = resolve(process.argv[2] || here + '../../app/build/emu/app.wasm');
const srv = spawn(process.execPath, [here + 'server.mjs', '--sim', wasm], { stdio: ['pipe', 'pipe', 'inherit'] });
const waiting = new Map(), used = new Set();
let id = 0, fails = 0, buf = '';
srv.stdout.on('data', d => {
  buf += d;
  for (let n; (n = buf.indexOf('\n')) >= 0;) { const m = JSON.parse(buf.slice(0, n)); buf = buf.slice(n + 1); if (waiting.has(m.id)) { waiting.get(m.id)(m); waiting.delete(m.id); } }
});
const rpc = (method, params) => new Promise(r => { waiting.set(++id, r); srv.stdin.write(JSON.stringify({ jsonrpc: '2.0', id, method, params }) + '\n'); });
const tool = async (name, args = {}) => { used.add(name); const m = await rpc('tools/call', { name, arguments: args }); return { text: m.result.content[0].text, error: !!m.result.isError }; };
const check = (ok, what) => { console.log(`  ${ok ? 'ok  ' : 'FAIL'} ${what}`); if (!ok) fails++; };
const like = (t, re, what) => check(re.test(t), `${what}${re.test(t) ? '' : `: got "${t.slice(0, 200)}"`}`);

const init = await rpc('initialize', { protocolVersion: '2025-06-18' });
check(init.result.serverInfo.name === 'ohmblobs' && /pet_status/.test(init.result.instructions), 'it introduces itself, and says where to start');
const tools = (await rpc('tools/list')).result.tools;
check(tools.length >= 14 && tools.every(t => t.description && t.inputSchema.type === 'object'), `${tools.length} tools, each described`);
check(JSON.stringify(tools) === execFileSync(process.execPath, [here + 'server.mjs', '--tools'], { encoding: 'utf8' }).trim(), '--tools lists the same');

let r = await tool('pet_status');
like(r.text, /baby Algor[\s\S]*Food .*70[\s\S]*Today's key: [A-G]#? \w+ \(/, 'pet_status: its stage, species, stats and the key of the day');
like(r.text, /emulator/, '... and says it is the emulator, not an FM-1');
like((await tool('read_screen')).text, /^HOME, .*FOOD \d+, JOY \d+/, 'read_screen: the page and how it is doing, in words');
r = await tool('care_guide');
like(r.text, /care: Caring for it[\s\S]*sick: The Sickness/, 'care_guide with no topic: the manual\'s sections');
like((await tool('care_guide', { topic: 'care' })).text, /Modal Cooking/, 'care_guide care: feeding is Modal Cooking');
like((await tool('list_parameters', { search: 'tone' })).text, /^tone \(Your tone, sound\): \d+%/m, 'list_parameters: a control, its kind and its value in words');
like((await tool('describe_sound')).text, /Envelope: Attack \d+ ms[\s\S]*Fm ratio x/, 'describe_sound: the envelope and the knobs in real units');
r = await tool('set_parameters', { values: { tone: '80%', 'sound.attack': '120 ms', tempo: 140 } });
like(r.text, /tone: 8\d%\nsound.attack: 1\d\d ms\ntempo: 140 BPM\nHeld/, 'set_parameters: by the words the screen shows, held until saved');
like((await tool('set_parameters', { values: { 'friend.pitch': 3 } })).text, /no friend is over/, '... a friend\'s control with no friend over says why');
check((await tool('set_parameters', { values: { tone: 'loud' } })).error, '... and a value it can\'t be is refused');
like((await tool('pet_status')).text, /held until saved/, 'pet_status says what a computer changed is held');
r = await tool('press_button', { button: 'ARP' });
like(r.text, /A FRIEND IS OVER/, 'press_button ARP: a friend comes over');
like((await tool('check_controls')).text, /No problems/, 'check_controls (with a friend over, so theirs too): no problems');
r = await tool('turn_knob', { knob: 'K3', clicks: 2, with: 'SEL' });
like(r.text, /It says: FRIEND'S VOICE/, 'turn_knob SEL + K3: the friend\'s voice');
r = await tool('play_notes', { notes: ['C4', 'E4', 'G4'], together: true, ms: 400 });
like(r.text, /^Played C4\+E4\+G4\./, 'play_notes: a chord, by name');
check((await tool('play_notes', { notes: [20] })).error, '... and a note off the keys is refused, with why');
like((await tool('panic')).text, /Silent/, 'panic');
like((await tool('check_pages')).text, /the diner \(a friend is over\)[\s\S]*trophy room\.\nNo problems/, 'check_pages with a friend over: ENV opens the diner, every page comes home');
like((await tool('check_feeding')).text, /^Not fed: a friend is over/, 'check_feeding with a friend over: says why not, and feeds nothing');
for (let i = 0; i < 5 && /A FRIEND IS OVER/.test((await tool('read_screen')).text); i++) await tool('press_button', { button: 'ARP' });   /* goodbye */
like((await tool('check_pages')).text, /feeding, Contour Bounce[\s\S]*trophy room\.\nNo problems/, 'check_pages: every page opens and comes home');
like((await tool('check_feeding')).text, /food \d+ → \d+[\s\S]*No problems/, 'check_feeding: a meal feeds it, and it is delighted');
like((await tool('save_changes')).text, /Saved/, 'save_changes');
check(!/held until saved/.test((await tool('pet_status')).text), '... and nothing is held after it');
like((await tool('check_everything')).text, /Controls:[\s\S]*Pages:[\s\S]*Feeding:/, 'check_everything: all three');

const untested = tools.map(t => t.name).filter(n => !used.has(n));
check(!untested.length, `every tool tested${untested.length ? `: not ${untested.join(', ')}` : ''}`);
srv.stdin.end();
console.log(fails ? `assistant: ${fails} FAILED` : 'assistant: all ok');
process.exit(fails ? 1 : 0);
