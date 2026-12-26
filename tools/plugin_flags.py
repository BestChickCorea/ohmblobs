#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""plugin/firmware_flags.cmake: how the browser emulator's build (fm1-base's tools/build.py --web) compiles the firmware,
so the plugin (plugin/) compiles the same firmware the same way, natively. It runs that build with a wrapper around
emcc that notes each command (emcc: Emscripten's, or tools/wasi's).

    tools/plugin_flags.py           writes it
    tools/plugin_flags.py --check   fails if the build's flags have changed since"""
import os
import shlex
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "plugin" / "firmware_flags.cmake"


def flags():
    emcc = shutil.which("emcc") or str(ROOT / "tools" / "wasi" / "emcc")
    with tempfile.TemporaryDirectory() as d:
        log = Path(d) / "log"
        w = Path(d) / "emcc"
        w.write_text(f'#!/bin/sh\nprintf "%s\\n" "$*" >> {shlex.quote(str(log))}\nexec {shlex.quote(emcc)} "$@"\n')
        w.chmod(0o755)
        env = dict(os.environ, PATH=f"{d}:{os.environ.get('PATH', '')}")
        subprocess.run([sys.executable, str(ROOT / "base" / "tools" / "build.py"), "app", "--web"], cwd=ROOT, env=env,
                       check=True, stdout=subprocess.DEVNULL)
        lines = [l.split() for l in log.read_text().splitlines()]   # (as emcc got them: a define's quotes are its own)
    o2 = next(l for l in lines if "-c" in l and l[l.index("-c") + 1].endswith(".c"))
    main = next(l for l in lines if any(a.endswith("emu_web.c") for a in l))
    keep = lambda l: [a for a in l if a.startswith(("-D", "-I", "-std="))]
    rel = lambda a: a.replace(str(ROOT), "${OB_ROOT}")
    units = sorted({rel(l[l.index("-c") + 1]) for l in lines if "-c" in l})
    q = lambda xs: "\n".join('  "' + rel(x).replace('"', '\\"') + '"' for x in xs)
    return (f"# made by tools/plugin_flags.py from the browser emulator's build: the same firmware, compiled the same way\n"
            f"set(OB_FW_UNITS\n{q(units)}\n)\nset(OB_FW_UNIT_FLAGS\n{q(keep(o2))}\n)\n"
            f"set(OB_FW_MAIN \"${{OB_ROOT}}/base/web/emu/emu_web.c\")\nset(OB_FW_MAIN_FLAGS\n{q(keep(main))}\n)\n")


if __name__ == "__main__":
    text = flags()
    if "--check" in sys.argv:
        if not OUT.exists() or OUT.read_text() != text:
            sys.exit("plugin/firmware_flags.cmake is not the emulator build's: run tools/plugin_flags.py")
        print("plugin flags: match the emulator build")
    else:
        OUT.write_text(text)
        print(f"plugin flags: {OUT.relative_to(ROOT)}")
