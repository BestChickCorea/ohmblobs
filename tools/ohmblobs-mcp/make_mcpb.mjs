// SPDX-License-Identifier: MPL-2.0
// The folder that becomes Ohmblobs.mcpb, the Claude desktop extension (tools/make_mcpb.sh installs its USB MIDI package
// and zips it):   node make_mcpb.mjs OUT ICON.png      (FM 101's tools/fm101-mcp/make_mcpb.mjs)
import { mkdirSync, copyFileSync, writeFileSync, readFileSync, rmSync } from 'node:fs';
import { execFileSync } from 'node:child_process';
import { fileURLToPath } from 'node:url';
const here = fileURLToPath(new URL('.', import.meta.url)), [out, icon] = process.argv.slice(2);
if (!out || !icon) { console.error('node make_mcpb.mjs OUT ICON.png'); process.exit(1); }
rmSync(out, { recursive: true, force: true });
const S = out + '/server/tools/ohmblobs-mcp/', W = out + '/server/web/control/';
mkdirSync(S, { recursive: true }); mkdirSync(W, { recursive: true });
for (const f of ['server.mjs', 'guide.json', 'package.json']) copyFileSync(here + f, S + f);
copyFileSync(here + '../../web/control/ob.js', W + 'ob.js');
writeFileSync(W + 'package.json', '{ "type": "module" }\n');
copyFileSync(icon, out + '/icon.png'); copyFileSync(here + '../../LICENSE', out + '/LICENSE');
writeFileSync(out + '/THIRD-PARTY-NOTICES.txt', `Ohmblobs's assistant (MPL-2.0, see LICENSE) carries these packages for USB MIDI, each under its own licence, whose text
is beside it in node_modules:
  @julusian/midi (MIT), with RtMidi (Copyright (c) 2003-2023 Gary P. Scavone, MIT-style)
  node-addon-api (MIT), pkg-prebuilds (MIT), and what they need
The source: https://github.com/BestChickCorea/ohmblobs (tools/ohmblobs-mcp).
`);
const pkg = JSON.parse(readFileSync(here + 'package.json', 'utf8'));
writeFileSync(out + '/package.json', JSON.stringify({ name: pkg.name, version: pkg.version, private: true, type: 'module', dependencies: pkg.dependencies }, null, 2) + '\n');
const tools = JSON.parse(execFileSync(process.execPath, [here + 'server.mjs', '--tools'], { encoding: 'utf8' })).map(({ name, description }) => ({ name, description }));
writeFileSync(out + '/manifest.json', JSON.stringify({
  manifest_version: '0.3', name: 'ohmblobs', display_name: 'Ohmblobs', version: pkg.version,
  description: 'An assistant for Ohmblobs, the musical pet in your FM-1: how it\'s doing and what it needs, its manual, and playing with it over USB.',
  long_description: 'With an M-VAVE FM-1 running Ohmblobs 0.21 or later plugged in over USB, Claude can look in on your pet: how hungry, happy and clean it is, what face it\'s pulling, what it needs and how to give it that (which button, which notes in today\'s mode), and anything in its manual: feeding, gremlins, games, chords, birds, friends, growing up, curing METAL.\n\nIt can read the screen in words, and play with it too: press buttons, turn knobs, play notes, and change any sound control by name. It saves only when you ask.\n\nAnd it can check that every control and page works, and that a meal feeds it (that one is a real meal).\n\nClaude can\'t hear your FM-1, so it will ask you what you hear.\n\nOn Windows, close the Controls page and the installer meanwhile: one program at a time can use the FM-1\'s MIDI port.\n\nUnofficial: not made or endorsed by M-VAVE.',
  author: { name: 'BestChickCorea' }, repository: { type: 'git', url: 'https://github.com/BestChickCorea/ohmblobs' }, license: 'MPL-2.0', icon: 'icon.png',
  server: { type: 'node', entry_point: 'server/tools/ohmblobs-mcp/server.mjs', mcp_config: { command: 'node', args: ['${__dirname}/server/tools/ohmblobs-mcp/server.mjs'], env: {} } },
  tools, keywords: ['virtual pet', 'synthesizer', 'FM-1', 'ear training', 'music', 'MIDI'],
  compatibility: { platforms: ['darwin', 'win32'], runtimes: { node: '>=20.0.0' } },
}, null, 2) + '\n');
console.log(`mcpb     ${tools.length} tools`);
