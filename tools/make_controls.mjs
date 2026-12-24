#!/usr/bin/env node
// SPDX-License-Identifier: MPL-2.0
// web/control/controls.json from the firmware itself (the emulator's app.wasm, which answers as an FM-1 does): every
// control as app/remote.inc describes it, how each value reads, and the voices' names, for a newly hatched pet. The
// Controls page shows it before an FM-1 is connected. (FM 101's tools/make_controls.mjs.)
//   node tools/make_controls.mjs app/build/emu/app.wasm            writes it
//   node tools/make_controls.mjs app/build/emu/app.wasm --check    fails if it is not what the firmware says
import { readFileSync, writeFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import { simLink } from './ob_sim.mjs';
import { Ob } from '../web/control/ob.js';

const [wasm, flag] = process.argv.slice(2);
const out = fileURLToPath(new URL('../web/control/controls.json', import.meta.url));
const ob = await new Ob(simLink(wasm)).open(), texts = {};
const { hatched, species, name } = await ob.state(), state = { hatched, species, name }, values = ob.values.slice();
for (const c of ob.controls) if (!c.choices) texts[c.key] = await ob.texts(c);
const json = JSON.stringify({ version: ob.version, state, controls: ob.controls, values, texts, names: await ob.names() }) + '\n';
const bare = s => s.replace(/"version":"[^"]*"/, '');
if (flag === '--check') {
  let had = '';
  try { had = readFileSync(out, 'utf8'); } catch (_) { /* none yet */ }
  if (bare(had) !== bare(json)) { console.error('web/control/controls.json is not what the firmware says: run node tools/make_controls.mjs app/build/emu/app.wasm'); process.exit(1); }
  console.log(`controls.json: matches the firmware (${ob.controls.length} controls)`);
} else { writeFileSync(out, json); console.log(`controls.json: ${ob.controls.length} controls, ${json.length} bytes`); }
process.exit(0);
