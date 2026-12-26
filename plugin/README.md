# Ohmblobs, the plugin (VST3 and AU)

The whole pet as an instrument in your DAW: the same firmware code as the FM-1 and the browser emulator, with its
screen, knobs, buttons and keys in the plugin window. MIDI notes from the track play its keys; it sings back as audio.
Each project keeps its own blob (the DAW saves it with the song).

**Download:** [Mac](https://github.com/BestChickCorea/ohmblobs/releases/latest/download/Ohmblobs-Plugin-Mac.zip)
(VST3 + AU, universal) · [Windows](https://github.com/BestChickCorea/ohmblobs/releases/latest/download/Ohmblobs-Plugin-Windows.zip)
(VST3, 64-bit). Each zip has a *How to install.txt*.

## Installing

**Mac.** Copy `Ohmblobs.component` to `~/Library/Audio/Plug-Ins/Components` and `Ohmblobs.vst3` to
`~/Library/Audio/Plug-Ins/VST3`. The plugin isn't signed by Apple (only signed ad hoc), so macOS blocks it until you
take off the "downloaded" mark, once, in Terminal:

    xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/Components/Ohmblobs.component ~/Library/Audio/Plug-Ins/VST3/Ohmblobs.vst3

**Windows.** Copy the `Ohmblobs.vst3` folder to `C:\Program Files\Common Files\VST3`. If the DAW doesn't list it,
right-click the downloaded zip, Properties, tick Unblock, and extract it again.

Then look for **Ohmblobs** (by BestChickCorea) among the instruments.

## Playing

- MIDI notes fold onto its 27 keys (F3 to G5 at octave 0); the octave buttons move them, as on the FM-1.
- Click the window, then your computer keys play it: `A S D F G H J K L ; '` white, `W E R Y U O P` black, `Z X`
  octave, Space PLAY. Shift holds SEL; or click SEL (it lights) then a button.
- Knobs: drag up and down, or scroll.
- It grows up while the DAW plays audio (most DAWs keep an instrument running while the project is open).
- One blob per DAW process for now: a second Ohmblobs in the same session stays quiet and says so.

## How it's made

`core/` wraps the browser emulator's platform (`base/web/emu/emu_web.c`: fm1-base's host simulator plus the app)
into a small C API: render audio at any sample rate (resampled from the FM-1's 44117.6 Hz), feed notes, read the
screen and lights, save and restore the pet. `src/` is the [DPF](https://github.com/DISTRHO/DPF) plugin (DSP and
NanoVG window). The compile flags come from the emulator's own build: `tools/plugin_flags.py` writes
`firmware_flags.cmake` (and `--check` tells whether it's current).

    python3 base/tools/build.py app --host          # the firmware's generated headers
    cmake -S plugin -B build/plugin -DCMAKE_BUILD_TYPE=Release
    cmake --build build/plugin                       # VST3 (+ AU on a Mac) in build/plugin/bin
    (cd build/plugin && ctest)                       # the core's test

On a Mac add `-DCMAKE_OSX_ARCHITECTURES="arm64;x86_64"` for a universal build; for Windows from Linux,
`-DCMAKE_TOOLCHAIN_FILE=$PWD/plugin/cmake/mingw-w64.cmake`. `-DOB_STANDALONE=ON` adds a standalone (JACK) app.
GitHub builds and checks all of them (`.github/workflows/plugin.yml`: pluginval on each, auval on the Mac) and
attaches the zips to each release.

VST is a registered trademark of Steinberg Media Technologies GmbH. Audio Unit is a trademark of Apple Inc.
