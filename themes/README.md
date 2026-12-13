# Theme packs: drawing the art

The pet runs on the drawing code in `app/pet_draw.h` (the placeholders). Every
part of the picture can be replaced by a drawn sprite. A theme pack is a folder
of PNGs. Leave a PNG out and that part stays as its placeholder, so a pack can
start with a single eye and grow from there.

## Two ways to get your drawings onto the FM-1

- **Send them (no rebuilding).** Open **Ohmblobs Theme Studio.html** (in the
  site folder), drop in your PNGs, check the list, and press **Send to my
  FM-1**. Your theme appears on the FM-1 straight away, next to the built-in
  ones. The FM-1 keeps one theme of your own, up to 64 KB; sending another one
  replaces it. The Studio can also save it as `mytheme.thm`, which the
  emulator's **Load theme** button opens, and which
  `python3 base/tools/fm1_companion.py put mytheme.thm` sends from a terminal.
  `python3 tools/theme_pack.py --thm FOLDER mytheme.thm` makes the same file.
- **Build them in.** Put the folder in `themes/` (on GitHub: Add file > Upload
  files) and the next build carries it as a built-in theme, installed with the
  firmware. Built-in themes share 128 KB.

Either way, the drawings follow the same rules (below).

## The quick version

1. Copy a template from `themes/_templates/`. Each one is the largest size the
   sprite may be, with coloured **marker dots** already in place (see below).
2. Draw on the copy. Move the dots to where they belong on your drawing, or
   leave them where they are. Save it into your pack folder, for example
   `themes/mypack/body.png`. You don't need to erase the dots; the packer
   removes them.
3. Run `python3 tools/theme_pack.py --report` to see what the pack covers and
   how much room it takes.
4. Send it with the Theme Studio (or build it in). On the hatching screen, or
   at any time, hold **SEL** and turn **SELECT** to switch themes. The pet
   remembers its theme.

## Marker dots: telling the game where things go

You don't type any numbers. You put small dots of special colours on the
drawing, and the packer finds each one, remembers the spot, and paints over the
dot with the colours around it. Nothing of the dot is left on screen.

| Dot | Colour | Means |
|---|---|---|
| Pivot | magenta `#FF00FF` | the pixel that sits on the spot in the scene; for a body, the middle of the ground under its feet |
| Eyes | cyan `#00FFFF` | one dot on each eye (or one dot between them to keep the usual spacing) |
| Mouth | green `#00FF00` | the middle of the top lip |
| Head | yellow `#FFFF00` | the top of the head, where a hat sits |
| Chin | blue `#0000FF` | under the bottom lip, where a bow tie or soul patch goes |
| Hand | orange `#FF8000` | where a held prop (a mic, a handheld) goes |
| Back | purple `#8000FF` | the middle of the back, where wings, headphones or a cape hang |

The dots on a **body** decide where the eyes, mouth and every persona prop go.
A tall, lanky body puts its eye dots high and close together, a short round
one puts them low and wide, and the same pair of glasses lands on each face.
Each prop has its own pivot dot: on glasses, put it on the bridge of the nose;
on a hat, put it at the middle of the brim. Where a body dot meets a prop's
pivot dot, the two are joined.

In an animation strip, give each frame its own dots, so the face rides along
when the body breathes or sways. A frame without a dot uses the first frame's.
A drawing with no dots at all is placed where the placeholder pet's parts go.

Tips:

- Draw the dots with a **hard pencil or pixel brush**, about 2–3 px, with no
  soft edges, as the last layer. Soft edges make in-between colours that
  aren't read.
- The swatches are in `themes/_templates/`: `markers.swatches` (Procreate),
  `markers.aco` (Photoshop), `markers.gpl` (Krita, GIMP, Aseprite), and
  `markers.png` to pick from by eye.
- Avoid these exact colours in the art itself. Anything a few shades away is
  fine.
- `tools/theme_pack.py --report` lists which dots it found on each drawing.

## File names

| Name | Meaning |
|---|---|
| `ID.png` | one frame |
| `ID@N.png` | N frames side by side, all the same width |
| `s2.body.adult.png` | species-specific (s0..s3), tried before `body.png` |
| `theme.json` | optional: `{"name": "My Pack", "order": 2, "draw_scale": 1}` (a `"pivots"` entry here overrides a pivot dot, for anyone who would rather type numbers) |

`themes/catalog.json` lists every sprite ID with its largest size, its
anchor, its pivot, whether it is tinted, what it falls back to, and how many
frames it expects. The catalog is the contract between the art and the
firmware. Add a new ID there first, then hook it up in `pet_draw.h` with
`art_draw(THM_<ID>, ...)`. `theme_pack.py` writes the `THM_` names for you.

## Drawing by hand at a bigger size

Draw at 2×, 3× or 4× the screen size and set `"draw_scale"` in `theme.json`.
The packer shrinks the art to the screen's pixels, so a scanned pencil drawing
or a 4× canvas works. Each frame's size must divide evenly by the scale. The
dots are read before the shrink, so draw them at the big size too.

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

The built-in themes share 128 KB; the Sketchbook demo uses 42 % of it. A theme
you send has 64 KB of its own: the Sketchbook would take 84 %.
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
It includes a round body and a tall, thin one for the second species, each
with its own dots, plus the Jazz Cat's shades and beret. Turn KNOB 4 to preview
the Jazz Cat and watch the props land on either face.
It exists only to prove that the pipeline works. Your own drawings replace it.
