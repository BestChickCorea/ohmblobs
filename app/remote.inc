/* SPDX-License-Identifier: MPL-2.0 */
/* Ohmblobs from a computer, live over USB: the controls the knobs already turn, each by a name of its own, read, set and
 * described by the firmware itself, so the Controls page (web/control/ob.js) can't drift from it. The same messages as
 * FM 101's app/remote.inc and Subtract 101's, with Ohmblobs's own controls. Main loop only (the end of app.c).
 *
 * What a computer changes is held, not saved: the automatic saves wait until the page's Save (or SAVE on the FM-1, or a
 * settings page left there), so the page's Compare and Undo can't be written to the flash by accident. A computer that
 * goes quiet for OBR_LOST lets go: what it changed is then kept as a knob's turn would be.
 *
 * SysEx: F0 7D 4F 42 <cmd> .. F7 ("OB"); the answer is cmd | 0x40. A number is two 7-bit bytes, the high one first; a
 * value is sent + 8192. Scopes: 0 the sound (kept by Save, and what Compare compares), 1 the settings, 2 live (the
 * tempo and the mutation: the pet changes them itself, and they aren't kept).
 *   01 HELLO                         -> proto, controls:2, voices (Preset DNAs per species), 0, 0, "version"
 *   02 DESCRIBE i:2                  -> i:2, scope, list, lo:2, hi:2, "key" 0 "LABEL" 0 "choice" 10 "choice" ..
 *                                       list: 0 a number; 1 its choices follow; 2 named values (ask TEXT for them)
 *   03 DUMP                          -> every control's value:2, in order
 *   04 SET (i:2 value:2) ..          -> what each became:2 (the pet's own, before it hatches: as it was)
 *   05 STATE                         -> see obr_state
 *   06 ACT action args ..            -> action, 0 done, 1 not now, 2 not understood
 *   07 NAMES from:2                  -> from:2, then the Preset DNA names of the pet's species 0 ..
 *   08 TEXT i:2 value:2              -> value:2, then how the screen writes it 0, the next value's 0 .., as many as fit
 *   09 SCREEN                        -> what the screen shows, in words
 *   0A SAYS                          -> the caption's top line 0, its bottom line 0 (empty when none shows)
 *   0B PET                           -> how the pet is doing: see obr_pet
 *   7F                               -> not understood: the cmd */
#define OBR_PROTO 1u
#define OBR_MAX 340u                     /* what the FM-1's USB ring takes without a wait */
#define OBR_LOST 12000u                  /* ms with no word from the computer: it lets go */

enum {
    R_VOICE, R_TONE, R_PITCH, R_ECHO, R_LOOK, R_WEATHER, R_KEYS, R_FR_PITCH, R_FR_LOOK,
    R_SND0,                              /* the pet's Preset DNA, knob by knob (PV_K_*) */
    R_MIX0 = R_SND0 + PV_K_COUNT,        /* the mix's knobs (PV_M_*) */
    R_SET0 = R_MIX0 + PV_M_COUNT,        /* the settings */
    R_PACE = R_SET0, R_THEME, R_MUSICIAN, R_HELPER, R_BIG, R_CALM, R_CUES, R_SANDBOX,
    R_LIVE0, R_TEMPO = R_LIVE0, R_MUTATION,
    R_N
};
static const char *const OBR_KEY[R_SND0] = {"voice", "tone", "pitch", "echo", "colour", "weather", "keys.instrument",
                                            "friend.pitch", "friend.colour"};
static const char *const OBR_LABEL[R_SND0] = {"VOICE", "YOUR TONE", "ITS VOICE", "ECHO", "ITS COLOUR", "OUTSIDE",
                                              "YOU PLAY", "FRIEND'S VOICE", "FRIEND'S COLOUR"};
static const char *const OBR_SND_KEY[PV_K_COUNT] = {"sound.attack", "sound.decay", "sound.sustain", "sound.release",
                                                    "sound.p1", "sound.p2", "sound.p3", "sound.p4", "sound.vibrato", "sound.level"};
static const char *const OBR_MIX_KEY[PV_M_COUNT] = {"mix.evener", "mix.threshold", "mix.ratio", "mix.attack", "mix.release",
                                                    "mix.makeup", "mix.soft_top", "mix.fm_ease", "mix.ceiling", "mix.limit_release"};
static const char *const OBR_SET_KEY[R_LIVE0 - R_SET0] = {"settings.pet_time", "settings.theme", "settings.musician",
                                                          "settings.mix_helper", "settings.large_text", "settings.calm_motion",
                                                          "settings.cue_volume", "settings.sandbox"};
static const char *const OBR_SET_LABEL[R_LIVE0 - R_SET0] = {"PET TIME", "THEME", "MUSICIAN MODE", "MIX HELPER", "LARGE TEXT",
                                                            "CALM MOTION", "CUE VOLUME", "SANDBOX MODE"};
static const char *const OBR_MUSICIAN[3] = {"OFF", "SOFT", "DARK"};   /* (rec.musician: 0 off, 1 dark, 2 soft) */
static uint32_t obr_slot(void) { return pet.engine * PV_PRESETS + pet.preset; }   /* the pet's own Preset DNA */
static uint32_t obr_sources(uint8_t *src) { return sources(src); }

static void obr_range(uint32_t i, int32_t *lo, int32_t *hi)
{
    uint8_t src[PV_INSTRUMENTS + 1 + 4 * ENGINE_COUNT];
    *lo = 0;
    switch (i) {
    case R_VOICE: *hi = PV_PRESETS - 1; break;
    case R_PITCH: case R_FR_PITCH: *lo = -6; *hi = 6; break;
    case R_LOOK: case R_FR_LOOK: *hi = 5; break;
    case R_WEATHER: *hi = 3; break;
    case R_KEYS: *hi = (int32_t)obr_sources(src) - 1; break;
    case R_PACE: case R_MUSICIAN: *hi = 2; break;
    case R_THEME: *hi = (int32_t)art_count() - 1; break;
    case R_HELPER: case R_BIG: case R_CALM: case R_SANDBOX: *hi = 1; break;
    case R_CUES: *hi = 3; break;
    case R_TEMPO: *lo = 50; *hi = 200; break;
    case R_MUTATION: *hi = 255; break;
    default: *hi = 127; break;
    }
}
static uint32_t obr_list(uint32_t i)     /* 1: its choices in DESCRIBE; 2: named values, too many to send there */
{
    if (i == R_KEYS || i == R_THEME) return 2u;
    return i == R_VOICE || i == R_LOOK || i == R_FR_LOOK || i == R_WEATHER || (i >= R_SET0 && i < R_LIVE0) ? 1u : 0u;
}
static uint32_t obr_scope(uint32_t i) { return i >= R_LIVE0 ? 2u : i >= R_SET0 ? 1u : 0u; }

static int32_t obr_get(uint32_t i)
{
    uint8_t src[PV_INSTRUMENTS + 1 + 4 * ENGINE_COUNT];
    uint32_t n, k;
    /* an edited knob reads where it was turned, as your sounds (SEL + GLO) keeps it: a stepped knob (an FM ratio) read
     * back from its value would land on its step's own place, and a click from there could come back to it */
    if (i >= R_SND0 && i < R_MIX0)
        return rec.snd_edited >> obr_slot() & 1u ? rec.snd[obr_slot()][i - R_SND0] : (int32_t)pv_preset_knob(pet.engine, pet.preset, i - R_SND0);
    if (i >= R_MIX0 && i < R_SET0) return rec.mix_edited == 1u ? rec.mixk[i - R_MIX0] : (int32_t)pv_mix_knob(i - R_MIX0);
    switch (i) {
    case R_VOICE: return pet.preset;
    case R_TONE: return rec.tone;
    case R_PITCH: return pet.voice;
    case R_ECHO: return rec.echo;
    case R_LOOK: return pet.fur_look;
    case R_WEATHER: return pet.weather;
    case R_KEYS:
        n = obr_sources(src);
        for (k = 0; k < n; k++) if (src[k] == rec.inst) return (int32_t)k;
        return 0;
    case R_FR_PITCH: return ui.visitor ? rec.friend_voice[ui.visitor - 1u] : 0;
    case R_FR_LOOK: return ui.visitor ? rec.friend_look[ui.visitor - 1u] : 0;
    case R_PACE: return rec.pace % 3u;
    case R_THEME: return pet.theme;
    case R_MUSICIAN: return rec.musician == 2u ? 1 : rec.musician == 1u ? 2 : 0;
    case R_HELPER: return rec.mixhelp;
    case R_BIG: return rec.big_text;
    case R_CALM: return rec.calm;
    case R_CUES: return rec.cues & 3u;
    case R_SANDBOX: return rec.sandbox;
    case R_TEMPO: return ui.bpm;
    case R_MUTATION: return ui.chaos;
    default: return 0;
    }
}
static void obr_text(uint32_t i, int32_t v, char *t)       /* t: 28 bytes */
{
    uint8_t src[PV_INSTRUMENTS + 1 + 4 * ENGINE_COUNT];
    t[0] = 0;
    if (i >= R_SND0 && i < R_MIX0) { pv_knob_text(pet.engine, i - R_SND0, (uint32_t)v, t); return; }
    if (i >= R_MIX0 && i < R_SET0) { pv_mix_text(i - R_MIX0, (uint32_t)v, t); return; }
    switch (i) {
    case R_VOICE: text_set(t, pv_preset_name(pet.engine, (uint32_t)v % PV_PRESETS)); break;
    case R_TONE: case R_ECHO: int_text(v * 100 / 127, t); text_cat(t, "%"); break;
    case R_MUTATION: int_text(v * 100 / 255, t); text_cat(t, "%"); break;
    case R_PITCH: case R_FR_PITCH: voice_text(v, t); break;
    case R_LOOK: case R_FR_LOOK: text_set(t, LOOK_NAME[(uint32_t)v % 6u]); break;
    case R_WEATHER: text_set(t, WEATHER_NAME[(uint32_t)v & 3u]); break;
    case R_KEYS:
        if ((uint32_t)v < obr_sources(src)) source_name(src[v], t);
        break;
    case R_PACE: text_set(t, PACE_NAME[(uint32_t)v % 3u]); break;
    case R_THEME: text_set(t, art_name((uint32_t)v)); break;
    case R_MUSICIAN: text_set(t, OBR_MUSICIAN[(uint32_t)v % 3u]); break;
    case R_CUES: text_set(t, CUE_NAME[(uint32_t)v & 3u]); break;
    case R_HELPER: case R_BIG: case R_CALM: case R_SANDBOX: text_set(t, v ? "ON" : "OFF"); break;
    case R_TEMPO: int_text(v, t); text_cat(t, " BPM"); break;
    default: int_text(v, t); break;
    }
}
static const char *obr_label(uint32_t i)
{
    if (i < R_SND0) return OBR_LABEL[i];
    if (i < R_MIX0) return pv_knob_name(pet.engine, i - R_SND0);   /* (the species' own words for its knobs) */
    if (i < R_SET0) return pv_mix_name(i - R_MIX0);
    if (i < R_LIVE0) return OBR_SET_LABEL[i - R_SET0];
    return i == R_TEMPO ? "TEMPO" : "MUTATION";
}
static const char *obr_key(uint32_t i)
{
    if (i < R_SND0) return OBR_KEY[i];
    if (i < R_MIX0) return OBR_SND_KEY[i - R_SND0];
    if (i < R_SET0) return OBR_MIX_KEY[i - R_MIX0];
    if (i < R_LIVE0) return OBR_SET_KEY[i - R_SET0];
    return i == R_TEMPO ? "tempo" : "mutation";
}

/* a value, as the knob or the settings page would put it; the caption says it, as there */
static void obr_set(uint32_t i, int32_t v)
{
    uint8_t src[PV_INSTRUMENTS + 1 + 4 * ENGINE_COUNT];
    int32_t lo, hi;
    uint32_t k, slot;
    char t[28];
    obr_range(i, &lo, &hi);
    v = clamp(v, lo, hi);
    if (v == obr_get(i)) return;
    if (obr_scope(i) == 0u && !pet.hatched) return;   /* (an egg has no voice of its own to change) */
    if ((i == R_FR_PITCH || i == R_FR_LOOK) && !ui.visitor) return;
    if (i >= R_SND0 && i < R_MIX0) {     /* as your sounds (SEL + GLO) edit it: from the preset as made, the first time */
        slot = obr_slot();
        if (!(rec.snd_edited >> slot & 1u)) {
            for (k = 0; k < PV_K_COUNT; k++) rec.snd[slot][k] = (uint8_t)pv_preset_knob(pet.engine, pet.preset, k);
            rec.snd_edited = (uint16_t)(rec.snd_edited | 1u << slot);
        }
        rec.snd[slot][i - R_SND0] = (uint8_t)v;
        pv_preset_set(pet.engine, pet.preset, i - R_SND0, (uint32_t)v);
        obr_unsaved_rec = 1;
    } else if (i >= R_MIX0 && i < R_SET0) {
        if (rec.mix_edited != 1u) {
            for (k = 0; k < PV_M_COUNT; k++) rec.mixk[k] = (uint8_t)pv_mix_knob(k);
            rec.mix_edited = 1;
        }
        rec.mixk[i - R_MIX0] = (uint8_t)v;
        pv_mix_set(i - R_MIX0, (uint32_t)v);
        obr_unsaved_rec = 1;
    } else {
        switch (i) {
        case R_VOICE: pet.preset = (uint8_t)v; post(EV_SPECIES, pet.engine, pet.preset); obr_unsaved_pet = 1; break;
        case R_TONE: rec.tone = (uint8_t)v; post(EV_TONE, rec.tone, 0); obr_unsaved_rec = 1; break;
        case R_PITCH: pet.voice = (int8_t)v; obr_unsaved_pet = 1; break;
        case R_ECHO: rec.echo = (uint8_t)v; post(EV_ECHO, rec.echo, 0); obr_unsaved_rec = 1; break;
        case R_LOOK: pet.fur_look = (uint8_t)v; obr_unsaved_pet = 1; break;
        case R_WEATHER: pet.weather = (uint8_t)v; post(EV_RAIN, pet.weather == 2u ? 45u : 0u, 0); obr_unsaved_pet = 1; break;
        case R_KEYS:
            obr_sources(src);
            rec.inst = src[v];
            post(EV_PLAYER, rec.inst, 0);
            obr_unsaved_rec = 1;
            break;
        case R_FR_PITCH: rec.friend_voice[ui.visitor - 1u] = (int8_t)v; obr_unsaved_rec = 1; break;
        case R_FR_LOOK: rec.friend_look[ui.visitor - 1u] = (uint8_t)v; obr_unsaved_rec = 1; break;
        case R_PACE: rec.pace = (uint8_t)v; break;
        case R_THEME: pet.theme = (uint8_t)v; art_select(pet.theme); obr_unsaved_pet = 1; break;
        case R_MUSICIAN: rec.musician = (uint8_t)(v == 1 ? 2 : v == 2 ? 1 : 0); break;
        case R_HELPER: rec.mixhelp = (uint8_t)v; pv_mix_help(rec.mixhelp); break;
        case R_BIG: rec.big_text = (uint8_t)v; break;
        case R_CALM: rec.calm = (uint8_t)v; break;
        case R_CUES: rec.cues = (uint8_t)v; pv_cue_level(rec.cues); chime(); break;
        case R_SANDBOX: rec.sandbox = (uint8_t)v; if (!rec.sandbox) ui.persona_preview = 0; break;
        case R_TEMPO: ui.bpm = (uint16_t)v; break;
        case R_MUTATION: ui.chaos = (uint8_t)v; break;
        default: return;
        }
        if (i >= R_SET0 && i < R_LIVE0 && i != R_THEME) obr_unsaved_rec = 1;
    }
    if (i < R_LIVE0) rec_dirty = 1;
    if (obr_unsaved_pet) pet_dirty = 1;
    obr_text(i, v, t);
    app_say(obr_label(i), t);
    ui.redraw = 1;
    seq_update();
}

static uint8_t obr_out[OBR_MAX + 32u];
static uint32_t obr_n;
static void obr_begin(uint32_t cmd)
{
    static const uint8_t H[4] = {0xF0, 0x7D, 0x4F, 0x42};
    memcpy(obr_out, H, 4);
    obr_out[4] = (uint8_t)(cmd | 0x40u);
    obr_n = 5;
}
static void obr_1(uint32_t v) { if (obr_n < OBR_MAX) obr_out[obr_n++] = (uint8_t)(v & 0x7Fu); }
static void obr_2(uint32_t v) { obr_1(v >> 7); obr_1(v); }
static void obr_v(int32_t v) { obr_2((uint32_t)(v + 8192)); }
static void obr_s(const char *s) { while (*s) obr_1((uint8_t)*s++); }
static uint32_t obr_in2(const uint8_t *p) { return (uint32_t)p[0] << 7 | p[1]; }
static uint32_t obr_len(const char *s) { uint32_t n = 0; while (s[n]) n++; return n; }

/* STATE: flags, mode, species, stage, voices sounding, CPU %, the load's peak %, then the pet's name 0.
 * flags: 1 changed from here and not yet saved, 2 hatched, 4 a friend over, 8 singing, 16 something waits to be saved,
 * 32 Sandbox mode. mode: 0 home, 1 hatching, 2 a game or an event, 3 the settings, 4 your sounds, 5 another page */
static void obr_state(void)
{
    const uint32_t m = ui.mode == MODE_HOME ? (ui.ev ? 2u : 0u) : ui.mode == MODE_HATCH ? 1u : ui.mode == MODE_SETTINGS ? 3u
                     : ui.mode == MODE_SOUND ? 4u : 5u;
    obr_1((obr_holding() ? 1u : 0u) | (pet.hatched ? 2u : 0u) | (ui.visitor ? 4u : 0u) | (seq.st_singing ? 8u : 0u)
          | (want_pet_save || want_rec_save ? 16u : 0u) | (rec.sandbox ? 32u : 0u));
    obr_1(m);
    obr_1(pet.engine);
    obr_1(pet.stage);
    obr_1(PET_FAR(pv_busy)());
    obr_1((uint32_t)plat_cpu_pct());
    obr_1(load_peak / 10u > 127u ? 127u : load_peak / 10u);
    obr_s(pet.hatched ? SPECIES[pet.engine % ENGINE_COUNT] : "EGG");
    obr_1(0);
}
static void obr_says(void)               /* the caption, while it shows */
{
    if ((int32_t)(plat_ms() - ui.msg_until) < 0) {
        obr_s(ui.msg[0]);
        obr_1(0);
        obr_s(ui.msg[1]);
    } else {
        obr_1(0);
    }
    obr_1(0);
}
static const char *const OBR_MODE[14] = {"HATCHING: PICK AN EGG", "HOME", "FEEDING", "THE DINER", "CONTOUR BOUNCE",
                                         "INTERVAL HURDLES", "A TANTRUM", "ASLEEP", "THE TROPHY ROOM", "SETTINGS",
                                         "YOUR SOUNDS", "THE WALKING PATH", "CHORD SANDWICHES", "THE TOWN CLOCK"};
static const char *const OBR_FACE[FACE_COUNT] = {"CONTENT", "HAPPY", "DELIGHTED", "LISTENING", "SAD", "HUNGRY", "GRUMPY",
                                                 "SLEEPY", "SURPRISED", "BLEH"};
static const char *const OBR_STAGE[4] = {"EGG", "BABY", "TEEN", "ADULT"};
static void obr_n10(int32_t v) { char t[12]; int_text(v, t); obr_s(t); }
/* the screen in words: the page, the caption, the instruction under it, and how it's doing */
static void obr_screen(void)
{
    obr_s(OBR_MODE[ui.mode % 14u]);
    if (ui.mode == MODE_HOME) { obr_s(", "); obr_s(ROOM_NAME[pet.room & 7u]); }
    if (ui.ev) { obr_s(". EVENT: "); obr_s(EVENT_NAME[ui.ev % EVT_COUNT]); }
    if (ui.visitor) { obr_s(". A FRIEND IS OVER: "); obr_s(SPECIES[(ui.visitor - 1u) % ENGINE_COUNT]); }
    obr_s(". ");
    if ((int32_t)(plat_ms() - ui.msg_until) < 0 && ui.msg[0][0]) {
        obr_s("CAPTION: "); obr_s(ui.msg[0]);
        if (ui.msg[1][0]) { obr_s(": "); obr_s(ui.msg[1]); }
        obr_s(". ");
    }
    if (ui.hint[0][0]) {
        obr_s("INSTRUCTION: "); obr_s(ui.hint[0]);
        if (ui.hint[1][0]) { obr_s(" "); obr_s(ui.hint[1]); }
        obr_s(". ");
    }
    if (pet.hatched && ui.mode != MODE_HATCH) {
        obr_s("FOOD "); obr_n10(pet.hunger); obr_s(", JOY "); obr_n10(pet.happiness);
        obr_s(", CLEAN "); obr_n10(pet.cleanliness); obr_s(", METAL "); obr_n10(pet.sickness);
        obr_s(". IT LOOKS "); obr_s(OBR_FACE[face_now() % FACE_COUNT]);
        obr_s(". TODAY: "); obr_s(NOTE_NAME[ui.day_root % 12u]); obr_s(" "); obr_s(MODE_NAME[ui.day_mode % PET_MODE_COUNT]); obr_s(".");
    }
}
/* PET: hatched, stage, species, preset, food, joy, clean, metal (0..100 each), metal stage, face, persona, leaning,
 * hour, minute, today's root, today's mode, meals today, age in pet-hours:2, awards, the lowest key's note, keys, mode,
 * event, friend (species + 1, 0 none), room; then its name 0, species 0, persona 0, leaning 0 */
static void obr_pet(void)
{
    uint32_t a = 0, k;
    for (k = 0; k < A_COUNT; k++) a += has_award(k) ? 1u : 0u;
    obr_1(pet.hatched); obr_1(pet.stage); obr_1(pet.engine); obr_1(pet.preset);
    obr_1(pet.hunger); obr_1(pet.happiness); obr_1(pet.cleanliness); obr_1(pet.sickness);
    obr_1(pet_metal_stage(pet.sickness)); obr_1(face_now()); obr_1(pet.persona); obr_1(leaning());
    obr_1(hour_now()); obr_1(pet.clock_min % 60u); obr_1(ui.day_root); obr_1(ui.day_mode);
    obr_1(pet.meals_today); obr_2(pet.age_h); obr_1(a);
    obr_1((uint32_t)key_note(0)); obr_1(NKEYS); obr_1(ui.mode); obr_1(ui.ev); obr_1(ui.visitor); obr_1(pet.room);
    obr_s(pet.name); obr_1(0);
    obr_s(SPECIES[pet.engine % ENGINE_COUNT]); obr_1(0);
    obr_s(pet.persona ? PERSONA[pet.persona % GENRE_COUNT] : ""); obr_1(0);
    obr_s(leaning() ? PERSONA[leaning() % GENRE_COUNT] : ""); obr_1(0);
}

static void obr_tick(uint32_t now)       /* a computer that went away lets go of its buttons, and of what it held */
{
    /* (signed: obr_heard can be a millisecond ahead of now, its | 1 or a message taken after this frame read the
     * clock; unsigned, that came out as weeks gone, and the computer's buttons and held changes were let go mid-press) */
    if (!obr_heard || (int32_t)(now - obr_heard) < (int32_t)OBR_LOST) return;
    obr_btn = 0;
    obr_keys = 0;
    if (obr_holding()) {
        obr_unsaved_pet = obr_unsaved_rec = 0;
        save_later(1, 1);                /* (kept, as a knob's turn would be) */
    }
    obr_heard = 0;
}

enum { OBR_SAVE = 2, OBR_NOTE = 3, OBR_PANIC = 4, OBR_BUTTON = 5, OBR_TURN = 6 };
static uint32_t obr_act(uint32_t act, const uint8_t *p, uint32_t n)
{
    switch (act) {
    case OBR_SAVE:                       /* what's held, saved now (as SAVE would: the flash, while you wait) */
        if (backup_held) return 1;
        if (pet.hatched) pet_save();
        rec_save();
        obr_unsaved_pet = obr_unsaved_rec = 0;
        want_pet_save = want_rec_save = 0;
        app_say("SAVED", "FROM THE COMPUTER");
        return 0;
    case OBR_NOTE: {                     /* note (MIDI), 1 down / 0 up: the key it sits on, as a finger would */
        int32_t k;
        if (n < 2u) return 2;
        k = note_key((int32_t)p[0]);
        if (k < 0) return 1;             /* (off the keys at this octave) */
        obr_keys = p[1] ? obr_keys | 1u << k : obr_keys & ~(1u << k);
        return 0;
    }
    case OBR_TURN:                       /* encoder (plat.h EN_*), clicks + 64 */
        if (n < 2u || p[0] >= NE) return 2;
        obr_enc[p[0]] += (int32_t)p[1] - 64;
        return 0;
    case OBR_PANIC:
        obr_btn = 0;
        obr_keys = 0;
        app_panic();
        return 0;
    case OBR_BUTTON:                     /* button (plat.h B_*), 1 down, 0 up: as on the panel */
        if (n < 2u || p[0] >= NB) return 2;
        obr_btn = p[1] ? obr_btn | 1u << p[0] : obr_btn & ~(1u << p[0]);
        return 0;
    default: return 2;
    }
}

int app_sysex(const uint8_t *p, uint32_t n)
{
    uint32_t i, at, cmd, list;
    int32_t lo, hi, v;
    char t[28];
    if (n < 4u || p[0] != 0x7Du || p[1] != 0x4Fu || p[2] != 0x42u)
        return 0;
    cmd = p[3];
    p += 4, n -= 4u;
    obr_heard = plat_ms() | 1u;
    obr_begin(cmd);
    if (cmd == 1u) {
        obr_1(OBR_PROTO);
        obr_2(R_N);
        obr_2(PV_PRESETS);
        obr_2(0);
        obr_1(0);
        obr_s(APP_VERSION);
    } else if (cmd == 2u && n == 2u && obr_in2(p) < R_N) {
        i = obr_in2(p);
        obr_range(i, &lo, &hi);
        list = obr_list(i);
        obr_2(i);
        obr_1(obr_scope(i));
        obr_1(list);
        obr_v(lo);
        obr_v(hi);
        obr_s(obr_key(i));
        obr_1(0);
        obr_s(obr_label(i));
        obr_1(0);
        if (list == 1u)
            for (v = lo; v <= hi; v++) {
                obr_text(i, v, t);
                if (v > lo) obr_1(10);
                obr_s(t);
            }
    } else if (cmd == 3u) {
        for (i = 0; i < R_N; i++) obr_v(obr_get(i));
    } else if (cmd == 4u && n >= 4u && n % 4u == 0u) {
        for (at = 0; at < n; at += 4u) {
            i = obr_in2(p + at);
            if (i >= R_N) { obr_2(0); continue; }
            obr_set(i, (int32_t)obr_in2(p + at + 2u) - 8192);
            obr_v(obr_get(i));
        }
    } else if (cmd == 5u) {
        obr_state();
    } else if (cmd == 6u && n >= 1u) {
        obr_1(p[0]);
        obr_1(obr_act(p[0], p + 1, n - 1u));
        ui.redraw = 1;
    } else if (cmd == 7u && n == 2u) {
        obr_2(obr_in2(p));
        for (i = obr_in2(p); i < PV_PRESETS; i++) {
            obr_s(pv_preset_name(pet.engine, i));
            obr_1(0);
        }
    } else if (cmd == 8u && n == 4u && obr_in2(p) < R_N) {
        i = obr_in2(p);
        obr_range(i, &lo, &hi);
        v = clamp((int32_t)obr_in2(p + 2) - 8192, lo, hi);
        obr_v(v);
        for (; v <= hi; v++) {
            obr_text(i, v, t);
            if (obr_n + obr_len(t) + 1u > OBR_MAX) break;
            obr_s(t);
            obr_1(0);
        }
    } else if (cmd == 9u) {
        obr_screen();
    } else if (cmd == 10u) {
        obr_says();
    } else if (cmd == 11u) {
        obr_pet();
    } else {
        obr_begin(0x3F);
        obr_1(cmd);
    }
    obr_out[obr_n++] = 0xF7;
    (void)plat_sysex_send(obr_out, obr_n);
    return 1;
}
