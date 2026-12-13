#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""A theme of your own, sent the way a computer sends it (the companion's files, base/tools/fm1_companion.py), to the
app in the host simulator (--serve): it arrives, it's drawn at once, it stays after a restart, it can be removed;
a damaged file is refused or ignored, never drawn from.
    python3 tests/theme_slot_test.py OUTDIR"""
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "base" / "tools"))
C = __import__("fm1_companion")
SLUG = subprocess.run([str(ROOT / "tools" / "brand_get.py"), "slug"], capture_output=True, text=True).stdout.strip()
HOST = ROOT / "app" / "build" / "host" / f"{SLUG}_host"
out = Path(sys.argv[1] if len(sys.argv) > 1 else "build/theme_slot")
out.mkdir(parents=True, exist_ok=True)
fails = 0


def check(what, ok, got=""):
    global fails
    print(f"  {'ok  ' if ok else 'FAIL'} {what}" + (f": {got}" if not ok and got != "" else ""))
    fails += not ok


def expect(link, what):
    return link.cmd("expect " + what)[-1].startswith("  ok")


thm = out / "mine.thm"
subprocess.run([sys.executable, str(ROOT / "tools" / "theme_pack.py"), "--thm", str(ROOT / "themes" / "sketchbook"),
                str(thm), "--name", "My Sketch"], check=True, capture_output=True)
data = thm.read_bytes()

link = C.ServeLink([str(HOST), "--serve", str(out)])
link.run(1200)
c = C.Client(link, tries=1)
h = c.hello()
check("companion: files", "files" in h["services"], h["services"])
files = c.files()
check("one file, mytheme.thm, empty", [f["name"] for f in files] == ["mytheme.thm"] and files[0]["size"] == 0, files)
check("its room holds the Sketchbook", files[0]["room"] >= len(data), (files[0]["room"], len(data)))
check("two themes built in (placeholders, Sketchbook)", expect(link, "themes 2"))
link.cmd("tap PLAY")
link.run(2500)
c.write(0, data)
link.run(200)
check("it arrives: three themes", expect(link, "themes 3"))
check("and it's drawn at once", expect(link, "theme 2") and expect(link, "user_theme 2"))
link.cmd("shot mine.png")
check("read back the same", c.read(0) == data)
link.run(4000)
link.cmd("reboot")
link.run(1200)
check("after a restart: still there, still drawn", expect(link, "themes 3") and expect(link, "theme 2"))
# a damaged one: its tables pointing past its end (the CRC is right: the companion checks only the transfer)
bad = bytearray(data)
bad[12 + 24:12 + 28] = (len(data) + 4096).to_bytes(4, "little")   # (the pack's sprite table offset: header 12 B)
c.write(0, bytes(bad))
link.run(200)
check("a damaged theme is not drawn from", expect(link, "themes 2") and expect(link, "user_theme 0"))
# and one whose sprites point past its end (deep check)
bad = bytearray(data)
sp0 = int.from_bytes(data[12 + 24:12 + 28], "little")
bad[sp0 + 20:sp0 + 24] = (len(data) - 2).to_bytes(4, "little")         # (sprite 0's rows: past the end)
c.write(0, bytes(bad))
link.run(200)
check("a theme with a sprite past its end is not drawn from", expect(link, "themes 2"))
c.write(0, data)
link.run(200)
check("a good one again", expect(link, "themes 3"))
c.delete(0)
link.run(200)
check("removed: back to two, the Sketchbook drawn", expect(link, "themes 2") and expect(link, "theme 1"))
link.close()
print(f"{fails} FAILED" if fails else "all ok")
sys.exit(1 if fails else 0)
