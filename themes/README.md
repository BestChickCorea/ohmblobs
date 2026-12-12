# Theme packs: drawing the art

The pet runs on the drawing code in `app/pet_draw.h` (the placeholders). Every
part of the picture can be replaced by a drawn sprite. A theme pack is a folder
of PNGs. Leave a PNG out and that part stays as its placeholder, so a pack can
start with a single eye and grow from there.

## The quick version

1. Copy a template from `themes/_templates/`. Each one is the largest size the
   sprite may be, and the magenta cross marks the pivot: the pixel that sits on
   the anchor point in the scene.
2. Draw on the copy. Erase the box and the cross. Save it into your pack folder,
   for example `themes/mypack/eye.png`.
3. Run `python3 tools/theme_pack.py --report` to see what the pack covers and
   how much room it takes.
4. Build (`./build.sh`) and open the emulator. On the hatching screen, or at any
   time, hold **SEL** and turn **SELECT** to switch themes. The pet remembers
   its theme.

## File names

| Name | Meaning |
|---|---|
| `ID.png` | one frame |
| `ID@N.png` | N frames side by side, all the same width |
| `s2.body.adult.png` | species-specific (s0..s3), tried before `body.png` |
| `theme.json` | optional: `{"name": "My Pack", "order": 2, "draw_scale": 1, "pivots": {"body": [52, 101]}}` |

`themes/catalog.json` lists every sprite ID with its largest size, its
anchor, its pivot, whether it is tinted, what it falls back to, and how many
frames it expects. The catalog is the contract between the art and the
firmware. Add a new ID there first, then hook it up in `pet_draw.h` with
`art_draw(THM_<ID>, ...)`. `theme_pack.py` writes the `THM_` names for you.

## Drawing by hand at a bigger size

Draw at 2×, 3× or 4× the screen size and set `"draw_scale"` in `theme.json`.
The packer shrinks the art to the screen's pixels, so a scanned pencil drawing
or a 4× canvas works. Each frame's size must divide evenly by the scale. Pivots
in `theme.json` are given in screen pixels, after the shrink.

## Colour

- Fully transparent pixels stay transparent. Semi-transparent pixels are
  rounded to on or off, because the screen has no alpha.
- Each sprite may use up to 255 colours. RGB565 merges near-identical shades.
- **Tint** (the sprites marked `tint` in the catalog: the body, the egg):
  grey pixels, whose R, G and B are within 12 of each other, take the pet's
  fur colour, scaled by how light the grey is. Mid-grey (196) gives the fur
  colour exactly. Lighter greys give highlights and darker greys give shading.
  Any coloured pixel (cheeks, outlines, a scarf) keeps its own colour. One body
  drawing therefore serves all four fur colours and every DNA preset.

## Animation

| Sprite | How its frames are used |
|---|---|
| `mouth` | frame 0 is closed and the last frame is wide open; the frame follows the voice's loudness |
| `body`, `egg` | idle loop (breathing, wobbling) |
| `gremlin`, `ui.bulb`, `diner.mug`, `room*.wall`, `room*.floor` | slow loops |

## Room

The art region is 256 KB. The demo Sketchbook pack uses about 17 % of it.
Run-length encoding makes flat colour cheap. Dithering and noise cost the
most. `--report` shows the size of each pack.

## The parts

- **Rooms**: `room0..7.wall` (240×160, from the top left), `room*.floor`
  (240×80, from y 160), `room*.prop` (a corner piece).
- **The pet**: `egg`, `body` (with optional `.teen` and `.adult`), `eye`,
  `eye.shut`, `pupil` (moves with the gaze), `mouth`.
- **Sickness**: `metal1..3.face` (overlays: corpse paint, spikes),
  `metal3.cape` (behind the body).
- **Adult personas**: `p1..p7.head/.eyes/.chin/.hand/.back`, the paper-doll
  props. If any of them is present, the placeholder props for that persona are
  not drawn.
- **Town and UI**: `gremlin`, `ui.hud`, `ui.bubble`, `ui.bulb`,
  `diner.counter/.mug/.pie`, `hurdle`.

The Algor's orbiting operator orbs stay as drawn code, because they are
computed from the sound.

## Making the Sketchbook demo again

`python3 tools/make_sketch_theme.py` redraws `themes/sketchbook/` with code.
It exists only to prove that the pipeline works. Your own drawings replace it.
