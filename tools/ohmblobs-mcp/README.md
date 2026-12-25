# Ohmblobs's assistant

Claude, looking in on your pet. Ask how it's doing, what it wants, or how to cure a bad case of METAL, and it can see
what your FM-1 shows and help. It can play with it too, and check that every control and page works.

## Use it

1. Install Ohmblobs 0.21 or later on the FM-1, and plug it in over USB.
2. Download `Ohmblobs.mcpb` from the [latest release](https://github.com/BestChickCorea/ohmblobs/releases/latest/download/Ohmblobs.mcpb),
   double-click it with the Claude desktop app installed, and choose Install.
3. Ask: *"How's my blob doing?"*, *"What does it want to eat?"* or *"Teach me the Walking Path."*

On Windows only one program at a time can use the FM-1's MIDI port, so close the Controls page and the installer meanwhile.

| It can | Tools |
| --- | --- |
| Look in on it | `pet_status`, `read_screen`, `care_guide` |
| See the sound | `list_parameters`, `describe_sound` |
| Play with it | `press_button`, `turn_knob`, `play_notes`, `set_parameters`, `save_changes`, `panic` |
| Check that it all works | `check_controls`, `check_pages`, `check_feeding`, `check_everything` |

It encourages rather than does: it tells you which button and which notes, and plays for you only when you ask. It can't
hear the FM-1, so it asks what you hear. What it changes is held on the FM-1 until you save (`save_changes`, or SAVE on
the FM-1). `check_feeding` feeds it a real meal, one of the day's three.

## How it fits together

| File | What |
| --- | --- |
| `server.mjs` | The tools: a Model Context Protocol server |
| `guide.json` | The manual (`docs/guide.html`) by section, made by `make_guide_json.mjs`. The tests fail if they differ |
| `../ob_sim.mjs` | The firmware itself (the emulator's `app.wasm`) in place of an FM-1 |
| `../../web/control/ob.js`, `../../app/remote.inc` | The messages, on the computer and in the firmware (the Controls page's too) |
| `test_mcp.mjs` | Every tool, over the real protocol. It fails if a tool goes untested |
| `make_mcpb.mjs`, `../make_mcpb.sh` | Make `Ohmblobs.mcpb`. The same files give the same bytes |

Without an FM-1: `node server.mjs --sim ../../app/build/emu/app.wasm` (a newly hatched pet). From a checkout with one:
`npm install` here, then `node server.mjs`.
