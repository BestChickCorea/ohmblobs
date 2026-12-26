# Changelog

Versions are `MAJOR.MINOR.PATCH` ([Semantic Versioning](https://semver.org/)). The project is still in `0.x`, so
any version can change what the pet saves or how it plays:

- **MINOR** (0.6.0 → 0.7.0): new features.
- **PATCH** (0.6.0 → 0.6.1): fixes only.
- **1.0.0**: the first version you'd hand to someone else for their FM-1.

The version lives in one place, `app/app.h` (`APP_VERSION`). `tools/release.sh X.Y.Z` makes a release: it checks
this file has an entry for it, runs the tests, commits, tags `vX.Y.Z`, and builds the versioned files. On the
FM-1, a release build's identity is the `id_prefix` plus the version (`FM-1_118` + `000600` for 0.6.0); a plain
`./build.sh` is a development build of the same version (`FM-1_11800`).

Each entry also says whether the saved pet carries over (its record has its own version, in `app.c`).

## [Unreleased]

- **New: Ohmblobs in your DAW.** The whole pet as a VST3 and AU instrument (`plugin/`), for a Mac (VST3 + AU,
  Apple silicon and Intel) and Windows (VST3): the same code as the FM-1 and the emulator, with its screen, knobs,
  buttons and keys in the plugin window. MIDI notes play its keys and it sings back; each project keeps its own
  blob, saved with the song. Not signed by Apple: the zip's *How to install.txt* has the one Terminal line that lets
  it run. GitHub builds both, checks them with pluginval (and auval on the Mac), and attaches
  `Ohmblobs-Plugin-Mac.zip` and `Ohmblobs-Plugin-Windows.zip` to each release. Built with DPF (ISC).
- The README, the front page, the manual (a new "In your DAW" section, and the assistant's copy of it), the
  installer, the emulator and READ_ME_FIRST all point to it.
- The firmware itself is unchanged; the pet's record carries over.

## [0.21.1] - 2026-12-24

- **Fixed:** buttons held from a computer (the assistant's SEL + ENV, SEL + HOME, SEL + a knob) were sometimes let go
  mid-press on a real FM-1, so SEL + ENV opened feeding instead of the Walking Path. The 12-second "the computer has
  gone" timer compared two clocks unsigned, and a message stamped a millisecond ahead of the frame read as weeks
  gone. The same slip could drop the Controls page's "wait for Save" hold and save its edits early. Found by the
  assistant's page check on a real FM-1.

The saved pet and records carry over unchanged.

## [0.21.0] - 2026-12-24

Faces, and an assistant.

- **An assistant.** `Ohmblobs.mcpb` (a release download) is a Claude desktop extension: with the FM-1 on USB, Claude
  can look in on the pet (food, joy, cleanliness, METAL, its face, today's key and mode with its notes, what it needs
  and how to give it that), read the screen in words, answer from the manual, and play with it (buttons, knobs,
  notes, any sound control by name). It can also check that every control and page works, and that a meal feeds it.
  It saves only when asked. The source: `tools/ohmblobs-mcp`, tested tool by tool against the firmware itself.
- The firmware answers four more USB messages for it: a note on its keys, a knob's clicks, the screen in words, and
  how the pet is doing.
- **Fixed:** on the Controls page, a stepped knob (Algor's FM ratio) jumped back after a nudge, so the arrow keys
  could get stuck on it. It now stays where it was turned, as the FM-1's own sound editor keeps it. (Found by the
  assistant's control check.)
- Tests: time limits on the Controls page's checks, so a hang fails in minutes.

The saved pet and records carry over unchanged (the same save format as 0.20.0).

- **Faces.** The pets aren't stuck with an open "O" any more: when they aren't singing they wear how they feel.
  Content (a little smile), happy (a smile, rosy cheeks), listening while you play, sad (worried brows, a frown, and a
  tear when it's very low), hungry (a wobbly mouth, a drip), grumpy (heavy lids, a cross brow, also when it's
  dirty or the METAL is setting in), sleepy at night, and for a moment: delighted (eyes shut with joy, a grin) at a
  good meal, an award or a sparkle; surprised when a friend knocks, or when you come back after a while; "bleh"
  (tongue out) at a bad meal. A visiting friend looks glad to be there. In both built-in looks, and over a theme
  pack's eyes; a pack's mouth still sings. Calm Motion keeps the tear and the drip still.

## [0.20.0] - 2026-12-24

Its sound from a computer, on one screen.

- **Controls from a computer.** A new Controls page (on the site, as the installer's second tab, and as
  "Ohmblobs Controls.html") changes its sound over USB on one screen: the main knobs, a picture of how its sound is
  made that is also the menu, and one editor for the part you pick, with the FM-1's own words beside it. A draggable
  envelope, real units (ms, Hz, dB, %), Undo, Compare (the saved sound, then your edits again), a reset on every
  control, Settings behind a gear, and "All controls" with everything at once. Works by keyboard and on a phone.
- The firmware answers the same USB messages as FM 101's and Subtract 101's (app/remote.inc): every control by name,
  read, set and described by the firmware itself. What a computer changes waits for its Save: the automatic saves
  hold off until then (or until SAVE on the FM-1); a computer that goes quiet for 12 s lets go, and its changes are
  kept as a knob's would be.
- Every sound knob now has its value in real units on the page (ms, s, Hz, dB, %, BPM), from the firmware.
- The page's installer copy says to install Ohmblobs 0.20 or later for its Controls.

The saved pet and records carry over unchanged (the save format is the same as 0.19.0's).

## [0.19.0] - 2026-12-23

Following the FM-1 firmware best practices: steady sound, safe saving, easier to read.

- **The sound runs from RAM.** The audio path (the voices, the sequencer, the cues, the output) now runs from the
  chip's fast RAM instead of from flash, so a slow flash read can't make it late. Its sound tables moved to RAM too.
- **It measures itself, and backs off if it must.** Every audio block is timed. If it nears its time budget, fewer
  voices play (8, then 6, then 4) and the mix helper's extras step aside; if it is late again and again, the sound
  stops for a moment rather than stuttering, and it all comes back once things are quiet.
- **Saves wait for quiet.** Writing to flash pauses everything for a moment (enough for a click mid-song), so the
  automatic saves (the counters, a milestone, a knob you turned) now wait until nothing is playing and no key has been
  pressed for a moment. SAVE, leaving a settings page, hatching and backups still save at once.
- **Big captions while you turn a knob**, for a second and a half after the last turn.
- New settings (GLO): **Large Text** (bigger words at the bottom, always), **Calm Motion** (no sparkles, nods or
  flickering lights) and **Cue Volume** (the chimes, taps and their chatter: Off, Quiet, Medium, Full; the music is
  unchanged). The settings list scrolls.
- fm1-base updated to its latest (6469d98).
- Releases: notes say how each was built (the compiler), what was tested on a real FM-1 and what wasn't, what happens
  to saved data, and the licence; the installer and README remind you to back up the whole FM-1 with M-Flasher.

The saved pet and records carry over (the record grows by 4 bytes: the new settings).

## [0.18.1] - 2026-12-14

- Trade answers no longer pile up voices. Some adults' answers (the Crooner's held notes, the Space Cadet's stretched
  ones, folk's thirds) could hold every note of your phrase at once, on top of its backing and your own notes: more
  than the synth's voices, and likely more than the FM-1 could render in time, which starves the screen (a freeze, a
  flicker). An answer now holds at most two notes at once (a third note ends the oldest), and its cues go out a few
  a frame, never into a nearly full queue.
- Decaying filter and follower values in the mix are set to zero once tiny (very small floats can be slow).
- Sandbox: Preview: Adult now answers trades in that adult's way too (to try them all).
- A stress test runs every adult's answer to busy phrases.

## [0.18.0] - 2026-12-13

Harmony, phase 4 of 4.
- The Town Clock (SEL + REC): the twelve keys round a clock a fifth apart. It hops one fifth at a time (a 5th up:
  clockwise; down: back) to a firefly a few stops away (farther as it grows); three fireflies. It drones each key it
  reaches; the short way's hop lights up. Full Circle for reaching all twelve, over time.
- Pivot Portals: now and then (always with SEL + ARP; not for a baby) a friend arrives humming a 5th up or down. A
  chord both keys share, the new key's V, its I: and you're both in its key until it leaves. The keys light chord by
  chord. Pivot Master.
- Two more awards (38); the trophy room's awards sit a little closer to fit.

## [0.17.0] - 2026-12-13

Harmony, phase 3 of 4.
- The Walking Path (SEL + ENV): five stops, I, IV or vi, the other, V, I, each walked on by its chord. Its pose is the
  chord's pull (home, leaning out, gazing up, on tiptoes until I); it hums each root. A baby needs the root and
  third; a teen or adult the triad. Out for a Walk.
- Chord Sandwiches (SEL + LFO): a root and fifth held; its mood over its head (sunny, rainy, and as it grows funky,
  dreamy, curious) names the filling (major 3rd, minor 3rd, b7, maj7, 4th). A wrong filling tells you the mood you
  made. Six rounds; Chord Sandwich for five on the first bite.
- Calling birds: play a bird's call alone at a window and it comes and answers: chickadee, mourning dove, Steller's
  jay, owl (night), cardinal, loon (night). Calls are interval shapes in any key. A field guide page in the trophy
  room; Birder for all six. A called bird looks like itself.
- Three more awards (36).
- The settings' mix helper text describes the evener, not the old step-back.

## [0.16.0] - 2026-12-13

Harmony, phase 2 of 4: jamming.
- SEQ cycles Duet, Trade, Bandleader, off (it was the duet alone). SEL + SEQ still picks the duet's interval.
- Trade (call and response): play a phrase (up to 8 notes) and pause a beat; it answers in your rhythm. A baby
  echoes (sometimes a wrong note); a teen moves it up or flips it; an unresolved phrase gets an answer that comes
  home; each adult answers its own way (jazz chromatic steps and swing, metal an octave down tremolo-picked to the
  flat 2, DJ stutters, folk thirds, ambient stretched, chiptune arpeggios, crooner held). Its song's tune rests
  while it answers; the backing plays on. Play over it and it stops to listen.
- Traded phrases count toward adult styles: chords, fast runs, 4ths and 5ths, long holds, held notes in key, a
  steady repeated note, the flat 2 while sick; plus a point toward its current leaning.
- Bandleader: hold chords and it solos over them, mostly from your chord's notes with passing tones between; long
  pads make it spacious, quick stabs make it busy, with runs up through your chord. It plays on while you lead.
- Quick echoes: playing a short phrase over its song, then pausing, sometimes gets it echoed back.
- Three new awards: Smooth Landing, Trading Fours, Bandleader (33 in all; there's room in the records for more).

## [0.15.0] - 2026-12-13

Harmony, phase 1 of 4.
- Safe Islands and Stepping Stones: while it sings, the chord it's on lights bright and the rest of its scale dim,
  moving with each change. A baby sees only the pentatonic. Its own sung notes no longer light the keys at home.
- Babies and teens sing each mode's own chords (they used to stay on the root): a baby a two-chord vamp, a teen
  four chords, around each mode's signature chord (Dorian's IV, Mixolydian's bVII, Lydian's II...). Adults' chords
  are sevenths.
- The Target Star (teens and adults): as each chord arrives, its 3rd (a teen's) or 7th (an adult's) blinks; hit it
  on the change for a golden chime.
- Landings: a chord tone sparkles; a tension note puts it on its tiptoes; stepping from there into the chord is a
  Smooth Landing (a bigger sparkle, a little joy).
- A chord badge names what you hold and where it sits in the day's key (F#m7 · iii7), inversions included.
- The Cadence Cure: V then I in the Key of the Day takes 10 METAL off, once a pet-hour; while it's sick the V's keys
  light, then the I's. Sweet (Lydian) meals take 3 off.
- Musician mode has three levels: Off, Soft (only home's keys glow, dim) and Dark (as before). A pet with it on
  keeps Dark.

## [0.14.1] - 2026-12-13

- The mix helper no longer puts you on top: the pet doesn't step back when you play. Instead an evener brings the
  pet and your instrument toward each other (halfway, up to 4 dB each way), so you play with it in an even mix.
  Equal notes used to sit about 9 dB apart (the pet louder); now about 2.
- The Mix, in your sounds (SEL + GLO, after the sixteen presets): the evener, the compressor's threshold, ratio,
  attack, release and makeup gain, the soft top, FM ease, and the limiter's ceiling and release. As made by
  default; Revert brings that back. The limiter's knobs work with the helper off too. Kept, and in backups; Erase
  everything resets them.
- The saved pet and your records carry over.

## [0.14.0] - 2026-12-13

- GLO opens the settings (before hatching too); SEL + SAVE no longer does. HOME or GLO goes back.
- Musician mode is a setting now (it was GLO on its own), kept with your settings rather than the pet. A pet that
  had it on keeps it on.
- The mix helper (a setting, on by default): a gentle bus compressor (3:1 above -9 dB, both sides together), a
  softer top end, FM brightness that eases off as notes go up (where FM gets harsh), and the pet stepping back a
  little while you play so you hear yourself. A limiter is always on, helper or not: nothing past 0.9, where before
  a pile-up could clip.
- Your sounds (SEL + GLO): edit any of the sixteen Preset DNAs knob by knob: attack, decay, sustain, release, the
  species' own four (FM ratio and brightness, cutoff and resonance, wave morph and scan, drum pitch and noise),
  vibrato and level. Your keys play the one you're editing; the pet sings your version too. An edited preset shows
  a star; REVERT (turn SELECT, then EDIT) brings it back as made. Your edits are kept, and in backups; Erase
  everything reverts them.
- The settings screen fits eight lines.
- The saved pet and your records carry over.

## [0.13.3] - 2026-12-13

- The Velvet Crooner path is now its own thing: crooning along means holding single notes (about half a second or
  more) in the key of its song while it sings. Before, any ordinary note played during one of its songs counted,
  so simply playing along could quietly overtake the style you'd been showing it, and a pet that had been leaning
  Chiptune all along could grow up a crooner.
- When a baby's or teen's leaning changes, it says so at the turn of the pet-hour ("CHANGING ITS TUNE / NOW
  LEANING ..."), so growing up holds no surprises.
- The web site's publish step waits up to 30 minutes for GitHub Pages (a deploy timed out at 10).
- The saved pet carries over, with the points it has.

## [0.13.2] - 2026-12-13

- Postcards are easier to answer. While one is open, only the keys of the requested mode light up, with its root
  notes brightest, instead of the keys of the song it's singing. The request names its root ("8 NOTES IN C#
  LOCRIAN"), the card on the floor shows the key and how many notes you've sent (3/8), and the corner shows the
  request's key rather than the song's.
- The saved pet carries over.

## [0.13.1] - 2026-12-13

- No more ear fatigue: a phrase plays at most four times in a row. The fifth time, one bar breaks it up (the
  Turing machine mutates freely for that bar and the drums play a fill), then the phrase comes back and may play
  four more times. This holds everywhere: songs, hangouts, PLAY, and while you play along over its loop.
- Phrases are two bars long (a 16-step Turing loop) instead of one, so a loop has more room before it comes round.
- The crooner's bells change shape with the tune instead of playing the same arpeggio every bar.
- The saved pet carries over.

## [0.13.0] - 2026-12-13

- Songs have a shape. A song is a row of sections; each section's tune is a motif that comes back when the section
  does (sometimes one note changed), so the Turing machine no longer just wanders or loops one bar. Every song ends
  on its home note.
- The form grows with the pet: a baby sings a tune and its echo; a teen sings AABA with a bridge up a fourth; each
  adult has its own. Jazz Cat: an AABA head, then (when it plays on) a solo chorus every other time round. Black
  Metal: riff, riff, a second riff on the flat two, the first riff. Club DJ: the beat alone, a build, the drop, a
  breakdown without drums, the drop. Folk: verse and chorus. Space Cadet: three long panels. Chiptune: a game loop
  with a B on the fifth. Crooner: AABA with quiet verses. A sick pet sings quiet verses and loud choruses.
- When a song plays on (PLAY, hangouts, the duet), each time round brings a new bridge, and every other time a new
  tune.
- Play along and it holds the section it's on as a backing loop, as before; stop and it carries on through the song.
- The saved pet carries over.

## [0.12.1] - 2026-12-13

- The corner of the screen shows the mode of its song, not of each bar: the Black Metal pet plays Phrygian with a
  Locrian bar every fourth bar, and the corner used to flip between the two every few seconds.
- Growing up is fairer. Playing earns each style at most one point a second, so a pet grows into what you spend your
  time on rather than whatever makes the most notes. Singing along (the Velvet Crooner) now means single notes in
  the key of its song while it sings; before, every note played during any song counted, so most pets became
  crooners.
- HOME says which adult a baby or teen is leaning toward, under the Key of the Day.
- A pet never played with grows into a surprise adult (not the Overlord), instead of always the Jazz Cat.
- The guide explains the paths, and no longer says KNOB 3 and KNOB 4 preview the Sickness and the adults (the
  settings do, in Sandbox mode).
- The saved pet carries over. Points it has already earned stay, so a pet far down the crooner path may still
  become one; HOME shows where it stands.

## [0.12.0] - 2026-12-12

- One look for every web page (`web/ohm.css`, added by `tools/brand_style.py`): lilac paper by day, twilight by
  night, teal and berry blobs, rounded headings and pill buttons. The emulator's FM-1 drawing keeps its own look.
  Used by the emulator, the guide, the Theme Studio, the installer, the front page and backup.
- The README has screenshots (`docs/readme/`): the pet, a friend, a bird, Contour Bounce, the diner, the overlord,
  the trophy room, settings, the emulator and the Theme Studio.
- The Theme Studio's size meter stays hidden until there is a theme to measure.
- The saved pet carries over (no change to what it saves).

## [0.11.1] - 2026-12-12

- The web site (GitHub Pages) has every part: the front page, the emulator (emu/), the installer (install/), the
  guide (manual/), the Theme Studio (studio/), the theme kit (kit/), and backup and restore (backup/). The front
  page says Ohmblobs.
- The theme kit as one zip (`tools/make_kit.sh`), on the site and beside the pages in a local build.
- The tests run without Node where there is none (the release builder).

## [0.11.0] - 2026-12-12

- A theme of your own, sent to the FM-1 over USB, no rebuilding: **Ohmblobs Theme Studio.html** packs your PNGs
  (names, sizes, frames and marker dots checked, each drawing previewed as the FM-1 will draw it) and sends the
  theme with fm1-base's companion services (Chrome or Edge). It appears at once beside the built-in themes and
  stays; sending another replaces it; the Studio can remove it. It can also save `mytheme.thm`.
- The FM-1 keeps it in a theme slot of 64 KB (two copies: a power cut while sending leaves the old one). A file
  sent from a computer is checked through before anything is drawn from it.
- The emulator's **Load theme** button takes a `mytheme.thm`, and keeps it between visits.
- `tools/theme_pack.py --thm FOLDER FILE` makes the same file; the Studio's packer (web/theme_pack.js) gives the
  same bytes as the Python one (tested).
- The built-in themes now share 128 KB (the Sketchbook uses 42 %); the other 128 KB is the theme slot.
- Saved pets, awards and settings carry over. Erase everything keeps your theme.

## [0.10.1] - 2026-12-12

- Hats and hair sit on top of the head in the Sketchbook drawing (the Velvet Crooner's quiff, the fedora): they
  were drawn 16 px low there and covered its eyes. A body drawing's yellow head dot now means the top of the head,
  where a brim sits, for drawn props and placeholder props alike (templates: 92 px above the foot).
- Fog outdoors drifts in soft dotted wisps near the ground, not lines across the whole sky.

## [0.10.0] - 2026-12-12

- Erase everything: the last line of the settings (SEL + SAVE). Turn SELECT to arm it, then EDIT within 5 s: the
  pet, every award, your bests, the hall of fame and the settings, all back to new. Any other knob disarms it.
  (SEL + EDIT is still a new egg that keeps your awards.)
- The emulator's "New egg" button says what it does: "Erase everything".

## [0.9.0] - 2026-12-12

- The name: **Ohmblobs** (it was Synthagotchi through 0.8.0). The firmware's ID stays FM-1_118, so it installs over
  Synthagotchi as an update, and your pet, awards and settings carry over. A pet kept in the browser emulator under
  the old name moves over the first time the Ohmblobs emulator opens.
- No more stuck notes:
  - a key let go after the octave changed (OCT buttons, or Contour Bounce jumping the keys) now ends the note it
    started (it used to end the note in the new octave, leaving yours sounding);
  - Contour Bounce left in the middle of one of its notes ends it;
  - a bird's or owl's call cut short (its event ending, or you going off to feed it) ends its note;
  - a safety net in the voice: none of the pets' own notes is held longer than 20 seconds.
- Saved pets and records carry over unchanged.

## [0.8.0] - 2026-12-12

- The knobs: alone, how things look; with SEL, how they sound. KNOB 1 its colour (SEL: mutation), KNOB 2 the sweep
  (SEL: its talking voice), KNOB 3 the weather outside: clear, fog, rain, snow (SEL: a visiting friend's voice),
  KNOB 4 a friend's colour (SEL: the echo), ALGORITHM the tempo (SEL: your instrument's tone). Each friend keeps its
  own voice and colour. Settings made with the knobs are saved 3 s after the last turn.
- Sandbox mode's previews (the Sickness, the adults) moved into the settings screen.
- The Sketchbook drawing is the default (pets from before 0.8.0 switch to it once; SEL + SELECT switches back).
- It breaks into song every 45 s to 2 1/2 minutes, and often right after something good: a tasty meal, an award, a
  bird's call echoed, a friend arriving, the morning, the rain.
- The lights flicker gently: a bare bulb on its cord stutters and sparks, the lamp dims; no more flashing stripes.
- Saved pets and records carry over (record versions: the pet 4, the records gain the friends' voices and colours).

## [0.7.0] - 2026-12-12

First changes after running on an FM-1.

- Static gremlins are drawn in front of everything, so you can always see their notes.
- They talk: a formant voice (a buzz through three vowel resonances) says little phrases of made-up syllables, each
  species with its own pitch and accent; questions rise, grumbles fall. A friend over: side conversations, turn by
  turn, with speech bubbles. Alone: a mutter now and then, "ooh?" at a bird. They hush while you play.
- Less singing: a song every 2 to 5 minutes, and a friend over no longer means singing nonstop.
- Settings (SEL + SAVE, before hatching too): Sandbox mode, pet time (Quick 30 s, Relaxed 5 min, Real Time 1 h a
  pet-hour), theme.
- Sandbox mode: the previews (KNOB 3 the Sickness, KNOB 4 the adults) and SEL + PLAY (things happen) live there now,
  with a SANDBOX tag; awards wait while it's on. Outside it, KNOB 3 is the echo and KNOB 4 your instrument's tone.
- Saved pets and records carry over (the records gain the settings).

## [0.6.0] - 2026-12-12

First version built for the FM-1 itself.

- Contour Bounce: the two notes can be anywhere from C2 to C#6, and the keys jump to the octave that holds them
  (the OCT button that way glows); they come back afterwards. Right direction: a point. The same interval: a silver
  star. The very notes: a gold star.
- Two awards: Silver Star, Golden Ear (30 in all).
- The FM-1 build: fm1-base's board support (felucca-bsp) fetched; the sequencer without `<string.h>`; the plain
  compiler barrier and a decimal seed, for fm1-base's device checks.
- Proper versioning: this file, `tools/release.sh`, version tags.
- Saved pets carry over.

## [0.5.0] - 2026-12-12

- The pet clock: a pet-hour is 30 s awake (prototype), four times faster asleep at night until 7. Needs move per
  pet-hour; up to three meals a day; a game played twice in an hour brings less joy. Midnight brings a new day and
  key (a power-on no longer does). The HUD shows the sun or moon and the hour; windows show dawn, day, dusk, night.
- Things happen on their own, by the time of day: a friend drops by (and leaves), rain, a bird or owl to echo, a
  deer, a postcard asking for a tune, the lights flicker, hiccups. Between them it wanders and looks around.
  SEL + PLAY (prototype) makes the next one happen.
- Two awards: Birdsong, Pen Pal.
- Saved pets carry over (record version 3: the clock and its age are added).

## [0.4.0] - 2026-12-12

- Your keys play your own instrument from a speaker in the corner, a little to the left; it listens and nods. Seven
  instruments, two to start, five unlocked by awards. SEL + PRESETS chooses; "its voice" plays the pet itself.
- The duet (SEQ) harmonises: a third, fifth, sixth or octave above each note you play (SEL + SEQ picks).
- 26 awards, personal bests and the hall of fame, kept in their own store object through a Fresh Start and in
  backups. The trophy room: SEL + HOME.
- Saved pets carry over. Backups made before 0.4.0 are a different format (version 1).

## [0.3.0] - 2026-12-12

- Theme packs: every part of the picture can be a drawn sprite, kept in the resource region; anything a pack leaves
  out stays a placeholder. SEL + SELECT switches. The Sketchbook demo pack, templates, and an artist's guide.
- Marker dots: coloured dots on a drawing say where its eyes, mouth, head, chin, hand and back are, so props sit on
  each body's own face. Swatches for Procreate, Photoshop, Krita, GIMP, Aseprite.
- The installer page carries the art.
- Saved pets carry over (record version 2: the theme).

## [0.2.0] - 2026-12-12

- Every name in one file (`brand.json`): the firmware, the species, the personas, the town, the rooms.
- Evolution into seven adults, the Corner Diner with friends, Contour Bounce, Rhythm Hurdles, Tempo Tantrum, the
  lullaby, static gremlins.
- The guide, the installer tooling, GitHub workflows (from Subtract 101's).

## [0.1.0] - 2026-12-12

- The first playable prototype on fm1-base: four species, the Turing-machine sequencer, the screen, the browser
  emulator.
