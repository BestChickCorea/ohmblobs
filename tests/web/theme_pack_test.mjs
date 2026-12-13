// The browser's packer (web/theme_pack.js) gives the same bytes as tools/theme_pack.py: the Sketchbook pack as a .thm,
// and the packs it reads back decode. node tests/web/theme_pack_test.mjs PYTHON_THM
import fs from "node:fs";
import path from "node:path";
import { createRequire } from "node:module";
import { readPNG } from "./png_read.mjs";
const require = createRequire(import.meta.url);
const root = path.resolve(path.dirname(new URL(import.meta.url).pathname), "../..");
const TP = require(path.join(root, "web/theme_pack.js"));
const cat = TP.catalog(JSON.parse(fs.readFileSync(path.join(root, "themes/catalog.json"), "utf8")));
const dir = path.join(root, "themes/sketchbook");
const sprites = [];
for (const f of fs.readdirSync(dir).filter((f) => f.endsWith(".png")).sort()) {
  const n = TP.parseName(f);
  sprites.push(TP.sprite(readPNG(path.join(dir, f)), cat[n.id], n.frames));
}
const mine = TP.blob([{ name: "My Sketch", sprites }]);
const py = fs.readFileSync(process.argv[2]);
let fails = 0;
const check = (ok, what) => { console.log((ok ? "  ok   " : "  FAIL ") + what); if (!ok) fails++; };
let first = -1;
for (let i = 0; i < Math.max(mine.length, py.length); i++) if (mine[i] !== py[i]) { first = i; break; }
check(first < 0, `the same bytes as theme_pack.py (${mine.length} and ${py.length}${first >= 0 ? ", first difference at " + first : ""})`);
const packs = TP.read(mine);
check(packs && packs.length === 1 && packs[0].name === "MY SKETCH" && packs[0].sprites.length === 14, "read back: one pack, 14 sprites");
const body = packs[0].sprites.find((s) => s.id === TP.fnv1a("body"));
const px = TP.decode(mine, body, 0, 0xF800);
let lit = 0;
for (let i = 3; i < px.length; i += 4) lit += px[i] > 0;
check(lit > 3000, `the body decodes (${lit} pixels)`);
let threw = "";
try { TP.sprite({ width: 300, height: 10, data: new Uint8ClampedArray(3000 * 4) }, cat["eye"], 1); } catch (e) { threw = e.message; }
check(/the most for eye/.test(threw), "too big: said plainly (" + threw + ")");
console.log(fails ? `${fails} FAILED` : "all ok");
process.exit(fails ? 1 : 0);
