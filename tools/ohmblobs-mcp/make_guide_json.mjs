#!/usr/bin/env node
// SPDX-License-Identifier: MPL-2.0
// guide.json: the manual (docs/guide.html), section by section, as plain text, for the assistant's care_guide. The
// manual stays the one place it is written; test_mcp.mjs fails if this copy differs.
//   node tools/ohmblobs-mcp/make_guide_json.mjs            writes it
//   node tools/ohmblobs-mcp/make_guide_json.mjs --check    fails if it is not the manual's
import { readFileSync, writeFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';

const root = new URL('../../', import.meta.url), out = fileURLToPath(new URL('./guide.json', import.meta.url));
export function guideSections(html) {
  const body = html.replace(/<nav[\s\S]*?<\/nav>/g, '').replace(/<script[\s\S]*?<\/script>/g, '').replace(/<style[\s\S]*?<\/style>/g, '');
  const parts = body.split(/<h2 id="([a-z0-9-]+)">([^<]*)<\/h2>/);
  const sections = [];
  for (let i = 1; i + 2 < parts.length + 1; i += 3) {
    const text = (parts[i + 2] ?? '')
      .replace(/<li>/g, '\n- ').replace(/<\/(p|ul|ol|table|tr|h3|figure)>/g, '\n').replace(/<(td|th)[^>]*>/g, ' | ')
      .replace(/<br\s*\/?>/g, '\n').replace(/<[^>]+>/g, '').replace(/&nbsp;/g, ' ').replace(/&amp;/g, '&').replace(/&lt;/g, '<')
      .replace(/&gt;/g, '>').replace(/&rarr;/g, '→').replace(/&times;/g, '×').replace(/&#39;|&rsquo;/g, '’').replace(/&quot;/g, '"')
      .replace(/\{\{NAME\}\}/g, 'Ohmblobs').replace(/[ \t]+/g, ' ').replace(/\n\s*\n+/g, '\n').trim();
    sections.push({ id: parts[i], title: parts[i + 1], text });
  }
  return sections;
}
if (import.meta.url === `file://${process.argv[1]}`) {
  const json = JSON.stringify({ sections: guideSections(readFileSync(new URL('docs/guide.html', root), 'utf8')) }, null, 1) + '\n';
  if (process.argv[2] === '--check') {
    let had = '';
    try { had = readFileSync(out, 'utf8'); } catch (_) { /* none yet */ }
    if (had !== json) { console.error('tools/ohmblobs-mcp/guide.json is not the manual: run node tools/ohmblobs-mcp/make_guide_json.mjs'); process.exit(1); }
    console.log('guide.json: matches the manual');
  } else { writeFileSync(out, json); console.log(`guide.json: ${JSON.parse(json).sections.length} sections`); }
}
