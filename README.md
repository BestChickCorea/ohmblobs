# Synthagotchi

A cozy, slightly uncanny musical pet that lives inside the M-VAVE FM-1. Hatch one of four synth creatures and care
for it by playing music: feed it phrases in the mode it craves, pop static gremlins with the filter, and jam while it
sings its own Turing-machine melodies. Neglect it and it slowly becomes a black metal overlord. Unofficial: not made
or endorsed by M-VAVE.

**Status: prototype (0.1-dev).** It runs in fm1-base's host simulator and in the browser emulator. It has not run on
an FM-1 yet.

**Try it:** open `site/Synthagotchi Emulator.html` in Chrome or Edge and click the screen (see `site/READ_ME_FIRST.txt`).

Built the way [Subtract 101](https://github.com/BestChickCorea/subtract-101) is: an app on
[fm1-base](https://github.com/charlesvestal/fm1-base) (MPL-2.0), on felucca-bsp. `base/` is a submodule pinned at
`cf3ad9c`.

## Layout

| Path | What |
| --- | --- |
| `app/app.c`, `app.h` | The app on fm1-base: the pet's life (stats, hatching, feeding, gremlins, visitors), input, lights, saving, and the bridge from the sequencer to the voice in `app_render` |
| `app/pet_draw.h` | The screen: eight town rooms, the creature (shaggy body, singing-O mouth, googly eyes, persona props, Sickness stages), HUD, bubble, captions. Drawn on fm1-base's canvas in six 240 × 40 strips |
| `app/pet/pet_seq.*` | The genre-morphing Turing Machine and Euclidean sequencer: integer-only, no allocation, ISR-safe (seqlock control) |
| `app/pet/pet_music.*` | Scales, modes, the 27-key LED masks |
| `app/pet/pet_voice.*` | The voice: Algor (FM), Bellows (VA), Spline (wavetable), Thump (drums), each with four Preset DNA; a drum kit; drive, tremolo, sidechain, wind, echo |
| `app/pet/pet_gfx.h` | The 240 × 240 coordinate map and the paper-doll anchors |
| `app/pet/pet_types.h`, `pet_config.h` | Shared enums and budgets |
| `app/fm1.toml` | Build settings. **`id_prefix` is a placeholder**: pick your own before a release |
| `app/tests/basic.txt`, `screens.txt` | Host simulator scripts: the whole app driven end to end; the screenshots in `docs/img` |
| `web/emulator.html`, `tools/make_emulator.py` | The emulator page (Subtract 101's, rebranded) and its one-file maker |
| `tools/build_web.sh`, `tools/wasi/emcc` | The emulator as one file in `build/site/` (`OUT=site` for the committed folder) |
| `tests/test_seq.c`, `tests/web/emu_smoke.mjs`, `tests/run_tests.sh` | Sequencer unit tests; the app.wasm headless; all of it |

## Build and test

    git clone --recursive <this repository>
    tests/run_tests.sh                       # sequencer tests + the host simulator (any Linux or macOS with cc)
    OUT=site tools/build_web.sh              # site/Synthagotchi Emulator.html (clang + wasi-libc, or Emscripten)
    python3 base/tools/build.py app          # the firmware: app/build/synthagotchi.fwsc (JieLi toolchain)

## The controls (prototype)

| Control | Hatching | Home |
| --- | --- | --- |
| Keys | hear the egg's voice | play its voice; it sings along, its melody holds still under yours |
| SELECT | the egg | walk around town (8 rooms) |
| PRESETS | Preset DNA | its voice |
| ALGORITHM | | tempo |
| KNOB 1 / 2 | | mutation / filter sweep (pops gremlins, Bellows inflates) |
| KNOB 3 / 4 | | *preview:* the Sickness / the adult personas' music |
| PLAY | hatch | a Strike of Inspiration |
| ENV | | feed it (Modal Cooking) |
| ARP / FX / SEQ | | ring a friend / Thump's frenzy / duet |
| GLO | | Musician Mode (no key hints) |
| SAVE / HOME | | tuck in / the Key of the Day |
| SEL + EDIT | | Fresh Start |

## Where the design doc changed, and why

- **No custom hardware layer.** fm1-base's `plat.h` is the platform: screen, keys, LEDs, audio, storage, screen
  reader. It is what makes the emulator, installer and site come for free.
- **Saving uses `plat_store_*`**, A/B sectors with a CRC, instead of a hand-made ring buffer. The save record is 52
  bytes. The doc's struct had `char name;` (one character) and int-sized enums; both are fixed.
- **"Lullaby & Dim" uses `plat_backlight`.** The FM-1's backlight pin also enables the keys, and fm1-base dims it
  without the keys going dark.
- **The idle gap is 30–90 s** in this prototype; the design says a few minutes (`seq_update` in app.c).
- **Life runs fast:** stats tick every 20 s awake, and a baby becomes a teen after 20 minutes. KNOB 3 and KNOB 4 are
  previews, so you can hear every stage and persona now.

## Next

Evolution from habits (counting chords, modes, knob tweaks), the Corner Diner Booth, Contour Bounce, Tempo Tantrum,
Rhythm Hurdles and the lullaby, the paper-doll sprites, an installer page and guide (Subtract 101's tools), then the
first run on an FM-1 (frame rate over SPI, the render's load).

Licence: MPL-2.0, as fm1-base's.
