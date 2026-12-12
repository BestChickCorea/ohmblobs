/* SPDX-License-Identifier: MPL-2.0 */
/* A musical virtual pet for the M-VAVE FM-1, on fm1-base. (Its name and every other name: brand.json.)
 *
 * Part of fm1-base's unity build (device/unity.c, host/plat_host.c), after the platform: gfx.c (cv_*) and
 * announce.c (ann_*) are in scope. The portable parts live in pet/: the Turing / Euclidean sequencer
 * (pet_seq), scales (pet_music) and the creature's voice (pet_voice), compiled at -O2 (fm1.toml o2).
 *
 * Threads: app_render runs in the audio interrupt and owns the sequencer's ISR half and the voice; the main
 * loop (app_frame) owns everything else and talks to the render through the key ring (main -> render) and a few
 * single-writer volatile words (render -> main).
 *
 * The care activities (the design doc's table), each a mode of the main loop:
 *   MODE_FEED     Modal Cooking      ENV                 play 8 notes in the mode it craves
 *   MODE_DINER    Corner Diner Booth ENV, a friend over  the friend holds root and fifth; play 12 up high
 *   MODE_BOUNCE   Contour Bounce     LFO                 it sings two notes: up or down?
 *   MODE_HURDLE   Rhythm Hurdles     REC                 tap crisp staccato notes on the lit beats
 *   MODE_TANTRUM  Tempo Tantrum      (it happens)        tap a steady beat to ground its runaway loop
 *   MODE_SLEEP    Lullaby & Dim      SAVE, low MASTER, or a slow low legato lullaby
 * Static gremlins (Clean) live on the floor in MODE_HOME. */
#include "fastmath.h"
#include "brand.h"
#include "pet_types.h"
#include "pet_music.h"
#include "pet_seq.h"
#include "pet_voice.h"
#include "pet_gfx.h"

#define SR 44117.647f                    /* the FM-1's measured rate (fm1-dev wiki: Audio Output) */

/* prototype pacing (the design's "days" are power-ons; these make a session show everything) */
#define TICK_MS 20000u                   /* the stats move every 20 s awake */
#define TEEN_AT_S (10u * 60u)            /* a teen after 10 minutes awake */
#define ADULT_AT_S (25u * 60u)           /* an adult (an evolution) after 25 */

/* ------------------------------------------------------------------ the pet's record (OBJ_PET) --- */
#define PET_MAGIC 0x31544753u            /* "SGT1" (a file tag, kept whatever the firmware is called) */
#define PET_VERSION 2u
typedef struct {                         /* the design doc's PetSaveData, fixed: a real name buffer, enums as bytes;
                                          * storage.c adds the A/B copies and the CRC */
    uint32_t magic;
    uint8_t version, hatched, engine, preset;
    char name[8];
    uint8_t fur, stage, persona, musician;
    uint8_t hunger, happiness, cleanliness, sickness;   /* 0..100 (hunger: 100 = full) */
    uint16_t session_day, souvenirs;     /* souvenirs: a Hybrid Preset from a diner hangout, bit = friend's species */
    uint32_t play_seconds;
    uint16_t habit[7];                   /* jazz, metal, dj, folk, ambient, chip, velvet points (the evolution) */
    uint16_t props_mask;
    uint8_t friends_met, room, octave_plus2, best_bounce;
    uint8_t theme;                       /* the theme pack drawn (0: the placeholders): added in version 2 */
    uint8_t rsv[3];
} pet_save_t;
#define PET_SIZE_V1 52u                  /* a version 1 record: everything before theme */
PET_STATIC_ASSERT(sizeof(pet_save_t) <= 64, pet_record_fits_64_bytes);
enum { H_JAZZ, H_METAL, H_DJ, H_FOLK, H_AMBIENT, H_CHIP, H_VELVET };   /* habit i -> persona i + 1 (GENRE_*) */

static pet_save_t pet;
static uint8_t pet_dirty;

/* the theme packs (pet_art.h, included with the drawing below) */
static uint32_t art_count(void);
static const char *art_name(uint32_t i);
static void art_select(uint32_t i);
static void art_init(void);

/* ------------------------------------------------------------------ names --- */
static const char *const SPECIES[ENGINE_COUNT] = BRAND_SPECIES;
static const char *const SPECIES_KIND[ENGINE_COUNT] = BRAND_SPECIES_KIND;
static const char *const SPECIES_LINE[ENGINE_COUNT] = BRAND_SPECIES_LINE;
static const char *const PERSONA[GENRE_COUNT] = BRAND_PERSONAS;
static const char *const ROOM_NAME[8] = BRAND_ROOMS;
static const uint8_t PERSONA_ROOM[GENRE_COUNT] = {0, 1, 2, 3, 4, 5, 6, 7};   /* an adult moves to its hangout */
static const char *const MODE_ABBR[PET_MODE_COUNT] = {"ION", "DOR", "PHR", "LYD", "MIX", "AEO", "LOC",
                                                      "MAJ", "MIN", "BLU", "WT"};
static const char *const MODE_NAME[PET_MODE_COUNT] = {"IONIAN", "DORIAN", "PHRYGIAN", "LYDIAN", "MIXOLYDIAN",
                                                      "AEOLIAN", "LOCRIAN", "MAJOR PENT", "MINOR PENT", "BLUES",
                                                      "WHOLE TONE"};
static const char *const NOTE_NAME[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
typedef struct { uint8_t mode; const char *taste, *dish; } food_t;   /* Modal Cooking: what each mode tastes like */
static const food_t FOODS[4] = {{PET_MODE_LYDIAN, "SWEET", "LYDIAN PIE"},
                                {PET_MODE_DORIAN, "SAVORY", "DORIAN STEW"},
                                {PET_MODE_PHRYGIAN, "SPICY", "PHRYGIAN CHILI"},
                                {PET_MODE_LOCRIAN, "SOUR", "LOCRIAN PICKLES"}};

/* ------------------------------------------------------------------ main -> render: the key ring --- */
enum { EV_ON, EV_OFF, EV_DRUM, EV_SPECIES, EV_ALL_OFF, EV_PET_ON, EV_PET_OFF, EV_HOLD_ON, EV_HOLD_OFF, EV_VISITOR };
#define RING 64u
static volatile uint32_t kring[RING];
static volatile uint32_t kring_w, kring_r;
static void post(uint32_t type, uint32_t a, uint32_t b)
{
    uint32_t w = kring_w;
    if (w - kring_r >= RING) return;     /* full: drop (a key mashed in a stalled frame) */
    kring[w % RING] = type | a << 8 | b << 16;
    kring_w = w + 1u;
}

/* ------------------------------------------------------------------ render --- */
static PetSeq seq;
static volatile int32_t sung_note = -1;  /* the melody note the pet sings now (for the key lights) */
static volatile uint8_t visitor_melodic; /* a melodic friend visits: it sings a third above */
static float gain_now;
static float buf_l[256], buf_r[256];

static uint8_t scale_up(uint8_t note, uint32_t steps)   /* the note `steps` degrees up, in the mode it sings */
{
    uint16_t mask = pet_music_pc_mask(seq.st_root_pc, (PetMode)seq.st_mode);
    uint32_t n = note;
    while (steps && n < 120u) {
        n++;
        if ((mask >> (n % 12u)) & 1u) steps--;
    }
    return (uint8_t)n;
}

static void seq_emit(void *ctx, const PetSeqEvent *e)
{
    (void)ctx;
    switch (e->type) {
    case PET_EV_NOTE_ON:
        pv_note_on(e->lane, e->note, e->vel);
        if (e->lane == PET_LANE_MELODY) {
            sung_note = e->note;
            if (visitor_melodic)
                pv_note_on(PV_LANE_HARMONY, scale_up(e->note, 2u), (uint32_t)e->vel * 3u / 4u);
        }
        break;
    case PET_EV_NOTE_OFF:
        pv_note_off(e->lane, e->note);
        if (visitor_melodic && e->lane == PET_LANE_MELODY)
            pv_note_off(PV_LANE_HARMONY, scale_up(e->note, 2u));
        if (e->lane == PET_LANE_MELODY && sung_note == e->note) sung_note = -1;
        break;
    case PET_EV_DRUM:
        pv_drum(e->note, e->vel);
        break;
    default:
        pv_param(e->param, e->value);
        break;
    }
}

void app_render(int32_t *lr, uint32_t n, uint32_t master_q12)
{
    uint32_t done = 0, i;
    float gain = (float)master_q12 / 4096.0f * 6000000.0f;
    while (kring_r != kring_w) {         /* the player's keys and the UI's cues */
        uint32_t m = kring[kring_r % RING], a = (m >> 8) & 0xFFu, b = m >> 16;
        kring_r = kring_r + 1u;
        switch (m & 0xFFu) {
        case EV_ON: pv_note_on(PV_LANE_PLAYER, a, b); break;
        case EV_OFF: pv_note_off(PV_LANE_PLAYER, a); break;
        case EV_DRUM: pv_drum(a, b); break;
        case EV_SPECIES: pv_all_off(); pv_species(a, b); break;
        case EV_PET_ON: pv_note_on(PV_LANE_MELODY, a, b); sung_note = (int32_t)a; break;
        case EV_PET_OFF: pv_note_off(PV_LANE_MELODY, a); sung_note = -1; break;
        case EV_HOLD_ON: pv_note_on(PV_LANE_HARMONY, a, b); break;
        case EV_HOLD_OFF: pv_note_off(PV_LANE_HARMONY, a); break;
        case EV_VISITOR: pv_visitor(a); break;
        default: pv_all_off(); break;
        }
    }
    while (done < n) {
        uint32_t c = n - done > 256u ? 256u : n - done;
        pet_seq_process(&seq, (uint16_t)c, seq_emit, 0);
        pv_render(buf_l, buf_r, c);
        for (i = 0; i < c; i++) {
            gain_now += (gain - gain_now) * 0.004f;          /* MASTER without a click */
            lr[2u * (done + i)] = (int32_t)fm_clampf(buf_l[i] * gain_now, -8388000.0f, 8388000.0f);
            lr[2u * (done + i) + 1u] = (int32_t)fm_clampf(buf_r[i] * gain_now, -8388000.0f, 8388000.0f);
        }
        done += c;
    }
}

void app_panic(void) { post(EV_ALL_OFF, 0, 0); }

/* ------------------------------------------------------------------ UI state --- */
enum { MODE_HATCH, MODE_HOME, MODE_FEED, MODE_DINER, MODE_BOUNCE, MODE_HURDLE, MODE_TANTRUM, MODE_SLEEP };
static struct {
    uint8_t mode, redraw;
    char msg[2][28];
    uint32_t msg_until;
    char hint[2][40];                    /* the activity's standing instruction (under a caption) */
    uint32_t keys, btn;
    uint32_t rng;
    uint32_t now;
    /* the day */
    uint8_t day_root, day_mode;
    /* the knobs */
    uint16_t bpm;
    uint8_t chaos, duet, frenzy, visitor;          /* visitor: 0 none, else SynthEngineType + 1 */
    uint8_t persona_preview;                       /* K4: hear an adult persona before it evolves */
    int8_t octave;
    int32_t knob_turns;                            /* K1/K2 detents: the DJ habit */
    /* hatching */
    uint8_t egg, egg_preset;
    /* care */
    uint8_t food, fed_notes, fed_good, fed_chord;  /* Modal Cooking / the diner */
    uint8_t gremlins, gremlin_note[4];
    int32_t sweep;                                 /* K2 turned clockwise since the last pop */
    uint32_t tick_at, quiet_master_at;
    /* Contour Bounce */
    uint8_t round, score, interval, answer_up, answered, first_key_set;
    int32_t first_key;
    uint32_t phase_at;                             /* when the current step of a game began */
    uint8_t phase;
    int8_t result;                                 /* -1 missed, 1 right, 0 none: shown a moment */
    /* Rhythm Hurdles */
    uint32_t beat0, period;
    uint8_t beat_done, hits, misses, jump;
    uint32_t tap_at, tap_beat;
    /* Tempo Tantrum */
    uint32_t taps[8];
    uint8_t ntaps;
    uint16_t calm_bpm;
    /* the lullaby */
    uint8_t lull;
    uint32_t key_at[NKEYS], last_off_at, last_note_dur;
    int32_t last_note;
    uint32_t last_on_at, last_key;
    /* the creature's body */
    float squash, stretch, inflate, look_x, look_y, door, diner, shake;
    uint32_t last_kicks, last_snares, blink_at, spikes_until;
    uint32_t anim;
    uint8_t holding[2];                            /* the diner friend's drone notes */
} ui;

static uint32_t rnd(void)
{
    ui.rng ^= ui.rng << 13; ui.rng ^= ui.rng >> 17; ui.rng ^= ui.rng << 5;
    return ui.rng;
}
static void text_cat(char *d, const char *s)
{
    while (*d) d++;
    while (*s) *d++ = *s++;
    *d = 0;
}
static void text_set(char *d, const char *s) { d[0] = 0; text_cat(d, s); }
static void int_text(int32_t v, char *b)
{
    char t[12];
    int n = 0;
    uint32_t u = (uint32_t)(v < 0 ? -v : v);
    do t[n++] = (char)('0' + u % 10u); while ((u /= 10u) && n < 11);
    if (v < 0) *b++ = '-';
    while (n) *b++ = t[--n];
    *b = 0;
}

void app_say(const char *a, const char *b)
{
    uint32_t i;
    char t[64];
    for (i = 0; i < 27u && a && a[i]; i++) ui.msg[0][i] = a[i];
    ui.msg[0][i] = 0;
    for (i = 0; i < 27u && b && b[i]; i++) ui.msg[1][i] = b[i];
    ui.msg[1][i] = 0;
    ui.msg_until = plat_ms() + 2200u;
    ui.redraw = 1;
    if (ann_on()) {
        t[0] = 0;
        text_cat(t, ui.msg[0]);
        if (ui.msg[1][0]) { text_cat(t, ". "); text_cat(t, ui.msg[1]); }
        ann_say(t, 0, ANN_NOW);
    }
}
static void hint(const char *a, const char *b)
{
    text_set(ui.hint[0], a ? a : "");
    text_set(ui.hint[1], b ? b : "");
}

static uint8_t stat_add(uint8_t v, int32_t d) { return (uint8_t)clamp((int32_t)v + d, 0, 100); }
static void habit(uint32_t h, uint32_t pts)
{
    uint32_t v = pet.habit[h] + pts;
    pet.habit[h] = (uint16_t)(v > 60000u ? 60000u : v);
}
static int busy(void) { return ui.mode >= MODE_FEED; }   /* an activity or sleep: the pet doesn't burst into song */

/* ------------------------------------------------------------------ the sequencer's controls --- */
static void seq_update(void)
{
    PetSeqControl c;
    pet_seq_control_defaults(&c);
    c.bpm = ui.bpm;
    c.day_root_pc = ui.day_root;
    c.day_mode = ui.day_mode;
    c.genre = pet.stage == STAGE_ADULT ? pet.persona : ui.persona_preview;
    c.sickness = pet.sickness;
    c.chaos = ui.mode == MODE_TANTRUM ? 255u : ui.chaos;
    c.turing_len = 8;
    c.run_mode = ((ui.duet || ui.visitor) && ui.mode == MODE_HOME) || ui.mode == MODE_TANTRUM ||
                         (ui.mode == MODE_DINER && ui.visitor == ENGINE_THUMP_DRUM + 1u)
                     ? PET_RUN_CONTINUOUS : PET_RUN_IDLE;
    c.resident = pet.engine;
    c.thump_present = pet.engine == ENGINE_THUMP_DRUM || ui.visitor == ENGINE_THUMP_DRUM + 1u;
    c.frenzy = ui.frenzy || ui.mode == MODE_TANTRUM;
    c.folk_six_eight = (uint8_t)(pet.session_day & 1u);
    c.idle_min_s = busy() ? 3600 : 30;   /* prototype: 30-90 s of quiet (the design: a few minutes) */
    c.idle_max_s = busy() ? 3600 : 90;
    pet_seq_apply(&seq, &c);
    if (busy() && c.run_mode == PET_RUN_IDLE) pet_seq_hush(&seq);   /* a song in progress ends: the activity's turn */
    visitor_melodic = ui.visitor && ui.visitor != ENGINE_THUMP_DRUM + 1u && ui.mode == MODE_HOME;
}

/* ------------------------------------------------------------------ the pet's life --- */
static void new_day(void)                /* each cold boot: a new Key & Mode of the Day */
{
    uint32_t h = (uint32_t)pet.session_day * 2654435761u ^ 0x5bd1e995u;
    h ^= h >> 15;
    ui.day_root = (uint8_t)(h % 12u);
    ui.day_mode = (uint8_t)((h >> 8) % 7u);
}

static void pet_defaults(void)
{
    uint32_t i;
    for (i = 0; i < sizeof pet; i++) ((uint8_t *)&pet)[i] = 0;
    pet.magic = PET_MAGIC;
    pet.version = PET_VERSION;
    pet.hunger = 70;
    pet.happiness = 70;
    pet.cleanliness = 90;
    pet.octave_plus2 = 2;
}

static void pet_load(void)
{
    int n;
    pet_defaults();
    n = plat_store_load(OBJ_PET, &pet, sizeof pet);
    if (n == (int)PET_SIZE_V1) {         /* an older record: the theme, the placeholders */
        pet.theme = 0;
        pet.version = PET_VERSION;
    } else if (n != (int)sizeof pet) {
        pet_defaults();
        return;
    }
    if (pet.magic != PET_MAGIC ||
        pet.engine >= ENGINE_COUNT || pet.preset >= PV_PRESETS || pet.persona >= GENRE_COUNT || pet.room > 7u)
        pet_defaults();
}

static uint8_t backup_held;
static int pet_save(void)                /* "Tuck In" and the milestones: the main loop only */
{
    int r;
    if (backup_held) return -1;          /* a backup streams the flash: no saving meanwhile */
    r = plat_store_save(OBJ_PET, &pet, sizeof pet);
    if (r == 0) pet_dirty = 0;
    return r;
}

void app_init(void)
{
    pv_init(SR);
    pet_load();
    pet.session_day++;                   /* each power-on is a new day (no clock on the FM-1) */
    new_day();
    ui.rng = 0x9E3779B9u ^ (uint32_t)pet.session_day * 7919u;
    ui.bpm = 92;
    ui.chaos = 64;
    ui.octave = (int8_t)(pet.octave_plus2 - 2);
    ui.mode = pet.hatched ? MODE_HOME : MODE_HATCH;
    ui.last_note = -1;
    pv_species(pet.engine, pet.preset);
    pet_seq_init(&seq, ui.rng);
    seq_update();
}

static void go_home(void)
{
    if (ui.holding[0]) { post(EV_HOLD_OFF, ui.holding[0], 0); post(EV_HOLD_OFF, ui.holding[1], 0); ui.holding[0] = 0; }
    ui.mode = MODE_HOME;
    hint(0, 0);
    seq_update();
}

static void evolve(void)                 /* a teen grows up into what it has heard most */
{
    uint32_t i, best = 0;
    for (i = 1; i < 7u; i++)
        if (pet.habit[i] > pet.habit[best]) best = i;
    pet.persona = (uint8_t)(best + 1u);
    if (pet.sickness >= 75u) pet.persona = GENRE_BLACK_METAL;   /* high Metal through adulthood: the Overlord */
    pet.stage = STAGE_ADULT;
    pet.room = PERSONA_ROOM[pet.persona];
    pet.props_mask |= (uint16_t)(1u << pet.persona);
    pet_save();
    seq_update();
    app_say("EVOLVED!", PERSONA[pet.persona]);
}

/* ------------------------------------------------------------------ care: feeding, the diner --- */
static void start_feed(void)
{
    if (ui.visitor) {                    /* a friend is over: the Corner Diner Booth, both fed */
        uint8_t root = (uint8_t)(48u + ui.day_root);
        ui.mode = MODE_DINER;
        ui.fed_notes = ui.fed_good = ui.fed_chord = 0;
        ui.diner = 0.0f;
        if (ui.visitor != ENGINE_THUMP_DRUM + 1u) {   /* the friend holds the root and the fifth */
            ui.holding[0] = root;
            ui.holding[1] = (uint8_t)(root + 7u);
            post(EV_VISITOR, ui.visitor - 1u, 0);
            post(EV_HOLD_ON, ui.holding[0], 70u);
            post(EV_HOLD_ON, ui.holding[1], 55u);
        }
        hint("PLAY UP HIGH IN", MODE_NAME[ui.day_mode]);
        seq_update();
        app_say("THE CORNER DINER", ui.visitor == ENGINE_THUMP_DRUM + 1u ? "THUMP KEEPS THE POCKET" : "A FRIEND HOLDS THE DRONE");
        return;
    }
    ui.food = (uint8_t)(rnd() % 4u);
    ui.fed_notes = ui.fed_good = ui.fed_chord = 0;
    ui.mode = MODE_FEED;
    hint("PLAY 8 NOTES IN", MODE_NAME[FOODS[ui.food].mode]);
    seq_update();
    app_say(FOODS[ui.food].taste, FOODS[ui.food].dish);
}

static void feed_note(uint32_t note)
{
    PetMode m = (PetMode)FOODS[ui.food].mode;
    uint32_t rel = (note + 12u - ui.day_root) % 12u;
    ui.fed_notes++;
    if (pet_music_note_in_mode((uint8_t)note, ui.day_root, m)) {
        ui.fed_good++;
        if (rel == 0u || rel == 7u || rel == pet_scales[m].semis[2]) ui.fed_chord++;   /* root, 3rd, 5th */
    }
    if (ui.fed_notes >= 8u) {            /* a phrase of eight: a meal */
        int32_t score = ui.fed_good * 100 / 8;
        char t[28] = "";
        pet.hunger = stat_add(pet.hunger, score * 35 / 100 + ui.fed_chord);
        pet.happiness = stat_add(pet.happiness, score / 12 + (pet.musician ? 5 : 0));
        if (m == PET_MODE_PHRYGIAN || m == PET_MODE_LOCRIAN) { pet.sickness = stat_add(pet.sickness, 4); habit(H_METAL, 2); }
        else habit(m == PET_MODE_DORIAN ? H_JAZZ : H_FOLK, (uint32_t)score / 25u);
        go_home();
        pet_dirty = 1;
        pet_save();                      /* a milestone: a craving met */
        int_text(score, t);
        text_cat(t, "% IN TASTE");
        app_say(score >= 75 ? "YUM!" : score >= 40 ? "NOT BAD" : "BLEH...", t);
    }
}

static void diner_note(uint32_t note, uint32_t k)
{
    if (k < 12u) return;                 /* up high: the friend has the low end */
    ui.fed_notes++;
    if (pet_music_note_in_mode((uint8_t)note, ui.day_root, (PetMode)ui.day_mode)) ui.fed_good++;
    if (ui.fed_notes >= 12u) {
        int32_t score = ui.fed_good * 100 / 12;
        uint32_t f = ui.visitor - 1u;
        char t[28] = "";
        pet.hunger = stat_add(pet.hunger, score * 30 / 100);
        pet.happiness = stat_add(pet.happiness, score / 8);
        habit(H_JAZZ, 1);
        if (score >= 60 && !(pet.souvenirs >> f & 1u)) {   /* a Hybrid Preset for the Scrapbook */
            pet.souvenirs |= (uint16_t)(1u << f);
            text_set(t, SPECIES[pet.engine]);
            text_cat(t, " X ");
            text_cat(t, SPECIES[f]);
            go_home();
            pet_save();
            app_say("SOUVENIR PATCH!", t);
            return;
        }
        go_home();
        pet_dirty = 1;
        pet_save();
        int_text(score, t);
        text_cat(t, "% IN TUNE");
        app_say("WHAT A HANGOUT", t);
    }
}

static void gremlin_check(void)          /* static gremlins appear as the cabin gets dusty */
{
    uint8_t want = pet.cleanliness >= 60u ? 0u : (uint8_t)((60u - pet.cleanliness) / 12u + 1u);
    if (want > 4u) want = 4u;
    while (ui.gremlins < want) {
        ui.gremlin_note[ui.gremlins] = (uint8_t)(rnd() % 12u);
        ui.gremlins++;
        ui.redraw = 1;
    }
}

static void pop_gremlin(const char *how)
{
    if (!ui.gremlins) return;
    ui.gremlins--;
    pet.cleanliness = stat_add(pet.cleanliness, 15);
    post(EV_DRUM, 39u, 90u);
    pet_dirty = 1;
    app_say("POP!", how);
}

/* ------------------------------------------------------------------ Contour Bounce --- */
#define BOUNCE_ROUNDS 6u
static void bounce_round(void)           /* it sings two notes: the interval shrinks as you get them right */
{
    int32_t a = 60 + (int32_t)(rnd() % 7u), b;
    ui.answer_up = (uint8_t)(rnd() & 1u);
    b = a + (ui.answer_up ? 1 : -1) * (int32_t)ui.interval;
    ui.first_key = clamp(a, 48, 84);
    ui.taps[0] = (uint32_t)a;            /* (the two notes, for the cue) */
    ui.taps[1] = (uint32_t)clamp(b, 40, 90);
    ui.phase = 0;
    ui.phase_at = ui.now;
    ui.answered = 0;
    ui.first_key_set = 0;
    ui.result = 0;
}
static void start_bounce(void)
{
    ui.mode = MODE_BOUNCE;
    ui.round = 0;
    ui.score = 0;
    ui.interval = 7;
    hint("UP OR DOWN?", "TURN A KNOB, OR PLAY TWO KEYS");
    seq_update();
    app_say("CONTOUR BOUNCE", "LISTEN: UP OR DOWN?");
    bounce_round();
    ui.phase_at = ui.now + 600u;         /* a breath first */
}
static void bounce_answer(int up)
{
    if (ui.phase < 4u || ui.answered) return;
    ui.answered = 1;
    if ((up != 0) == (ui.answer_up != 0)) {
        ui.score++;
        ui.result = 1;
        if (ui.interval > 1u) ui.interval--;   /* stealth: the next interval is smaller */
        post(EV_DRUM, 37u, 80u);
    } else {
        ui.result = -1;
        if (ui.interval < 7u) ui.interval++;
        post(EV_DRUM, 36u, 60u);
    }
    ui.phase = 5;
    ui.phase_at = ui.now;
}
static void bounce_step(void)
{
    uint32_t t = ui.now - ui.phase_at;
    if ((int32_t)(ui.now - ui.phase_at) < 0) return;
    switch (ui.phase) {
    case 0: post(EV_PET_ON, ui.taps[0], 90u); ui.phase = 1; ui.phase_at = ui.now; break;
    case 1: if (t >= 380u) { post(EV_PET_OFF, ui.taps[0], 0); ui.phase = 2; ui.phase_at = ui.now; } break;
    case 2: if (t >= 60u) { post(EV_PET_ON, ui.taps[1], 90u); ui.phase = 3; ui.phase_at = ui.now; } break;
    case 3: if (t >= 380u) { post(EV_PET_OFF, ui.taps[1], 0); ui.phase = 4; ui.phase_at = ui.now; } break;
    case 4: if (t >= 5000u) bounce_answer(!ui.answer_up); break;   /* too slow: a miss */
    case 5:
        if (t >= 900u) {
            if (++ui.round >= BOUNCE_ROUNDS) {
                char s[28] = "";
                int_text(ui.score, s);
                text_cat(s, " OF 6 RIGHT");
                pet.happiness = stat_add(pet.happiness, ui.score * 2);
                if (ui.score > pet.best_bounce) pet.best_bounce = ui.score;
                pet_dirty = 1;
                go_home();
                app_say(ui.score >= 5 ? "GREAT EARS!" : ui.score >= 3 ? "NICE BOUNCING" : "KEEP LISTENING", s);
            } else {
                bounce_round();
            }
        }
        break;
    default: break;
    }
}

/* ------------------------------------------------------------------ Rhythm Hurdles --- */
#define HURDLES 12u
static void start_hurdles(void)
{
    ui.mode = MODE_HURDLE;
    ui.period = 60000u / ui.bpm;
    ui.beat0 = ui.now + 4u * ui.period;  /* a count-in of four clicks */
    ui.beat_done = 0;
    ui.hits = ui.misses = 0;
    ui.tap_at = 0;
    ui.jump = 0;
    ui.phase = 0;
    hint("TAP SHORT ON EACH LIT BEAT", "CRISP: LET GO QUICKLY");
    seq_update();
    app_say("RHYTHM HURDLES", "1, 2, 3, 4...");
}
static int32_t hurdle_beat_now(void)     /* the beat nearest now (-4..-1 count-in), and how far from it */
{
    int32_t rel = (int32_t)(ui.now - ui.beat0) + (int32_t)ui.period * 4;
    return rel < 0 ? -5 : rel / (int32_t)ui.period - 4;
}
static void hurdle_key(int down)
{
    int32_t off = (int32_t)(ui.now - ui.beat0), p = (int32_t)ui.period, b, err;
    if (off < -p / 2) return;            /* still counting in */
    b = (off + p / 2) / p;
    err = off - b * p;
    if (down) {
        if (b >= (int32_t)HURDLES) return;
        ui.tap_at = ui.now;
        ui.tap_beat = (uint32_t)b;
        ui.phase = (uint8_t)(err > -110 && err < 110 ? 1u : 2u);   /* 1 on time, 2 off */
    } else if (ui.tap_at) {
        uint32_t held = ui.now - ui.tap_at;
        if (ui.phase == 1u && held < 220u) { ui.hits++; ui.jump = 12; ui.result = 1; }   /* on time and staccato: over! */
        else { ui.misses++; ui.result = -1; app_say(ui.phase == 1u ? "TOO STICKY" : "OFF THE BEAT", "SHORT AND ON TIME"); }
        ui.tap_at = 0;
    }
}
static void hurdle_step(void)
{
    int32_t b = hurdle_beat_now();
    if (b >= -4 && (uint32_t)(b + 4) >= ui.beat_done && b < (int32_t)HURDLES) {   /* a click on every beat */
        post(EV_DRUM, b < 0 ? 37u : 36u, b < 0 ? 70u : 100u);
        ui.beat_done = (uint8_t)(b + 5);
    }
    if (ui.jump) ui.jump--;
    if (b >= (int32_t)HURDLES + 1) {
        char s[28] = "";
        int_text(ui.hits, s);
        text_cat(s, " OF 12 CLEARED");
        pet.hunger = stat_add(pet.hunger, -3);    /* exercise: hungry */
        pet.happiness = stat_add(pet.happiness, ui.hits);
        habit(H_DJ, ui.hits / 3u);
        pet_dirty = 1;
        go_home();
        app_say(ui.hits >= 10 ? "SPEEDY!" : ui.hits >= 6 ? "GOOD HOPS" : "OOF, TRY AGAIN", s);
    }
}

/* ------------------------------------------------------------------ Tempo Tantrum --- */
static void start_tantrum(void)
{
    ui.mode = MODE_TANTRUM;
    ui.calm_bpm = ui.bpm;
    ui.ntaps = 0;
    ui.phase_at = ui.now;
    hint("TAP A STEADY BEAT", "ON ANY KEY, TO GROUND IT");
    seq_update();
    app_say("TEMPO TANTRUM!", "ITS LOOP IS RUNNING AWAY");
}
static void tantrum_tap(void)
{
    uint32_t i, mean, dev = 0, n;
    if (ui.ntaps < 8u) ui.taps[ui.ntaps++] = ui.now;
    else { for (i = 0; i < 7u; i++) ui.taps[i] = ui.taps[i + 1]; ui.taps[7] = ui.now; }
    if (ui.ntaps < 6u) return;
    n = ui.ntaps - 1u;
    mean = (ui.taps[ui.ntaps - 1u] - ui.taps[0]) / n;
    if (mean < 280u || mean > 1300u) return;
    for (i = 1; i < ui.ntaps; i++) {
        int32_t d = (int32_t)(ui.taps[i] - ui.taps[i - 1u]) - (int32_t)mean;
        if ((uint32_t)(d < 0 ? -d : d) > dev) dev = (uint32_t)(d < 0 ? -d : d);
    }
    if (dev * 100u < mean * 9u) {        /* every interval within 9 %: grounded, at your tempo */
        char s[28] = "";
        ui.bpm = (uint16_t)clamp((int32_t)(60000u / mean), 50, 200);
        ui.chaos = 64;
        int_text(ui.bpm, s);
        text_cat(s, " BPM, STEADY");
        pet.happiness = stat_add(pet.happiness, 8);
        pet_dirty = 1;
        go_home();
        app_say("GROUNDED", s);
    }
}
static void tantrum_step(void)
{
    if (ui.now - ui.phase_at > 30000u) {  /* it wears itself out */
        ui.bpm = ui.calm_bpm;
        ui.chaos = 64;
        pet.happiness = stat_add(pet.happiness, -5);
        go_home();
        app_say("...PHEW", "IT TIRED ITSELF OUT");
        return;
    }
    if ((ui.anim & 15u) == 0u) {         /* the runaway: tempo lurching */
        ui.bpm = (uint16_t)clamp((int32_t)ui.calm_bpm + (int32_t)(rnd() % 61u) - 20, 60, 200);
        seq_update();
    }
}

/* ------------------------------------------------------------------ sleep --- */
static void fall_asleep(const char *why)
{
    if (ui.mode == MODE_SLEEP) return;
    go_home();
    ui.mode = MODE_SLEEP;
    post(EV_ALL_OFF, 0, 0);
    seq_update();
    pet_save();
    app_say("ZZZ...", why);
}
static void wake(void)
{
    if (ui.mode != MODE_SLEEP) return;
    ui.mode = MODE_HOME;
    seq_update();
    app_say("GOOD MORNING!", "");
}

static void life_tick(void)
{
    int asleep = ui.mode == MODE_SLEEP;
    pet.play_seconds += TICK_MS / 1000u;
    pet.hunger = stat_add(pet.hunger, asleep ? -1 : -2);
    pet.cleanliness = stat_add(pet.cleanliness, asleep ? 0 : -2);
    if (asleep) pet.happiness = stat_add(pet.happiness, 2);
    if (pet.hunger < 30u || pet.cleanliness < 30u) pet.happiness = stat_add(pet.happiness, -2);
    if (pet.hunger < 20u || pet.cleanliness < 25u) pet.sickness = stat_add(pet.sickness, 2);
    else if (pet.hunger > 60u && pet.cleanliness > 60u) pet.sickness = stat_add(pet.sickness, -1);
    if (pet.sickness >= 50u) habit(H_METAL, 1);
    if (pet.stage == STAGE_BABY && pet.play_seconds >= TEEN_AT_S) {
        pet.stage = STAGE_TEEN;
        pet_save();
        app_say("GROWING UP!", "NOW A TEEN");
    } else if (pet.stage == STAGE_TEEN && pet.play_seconds >= ADULT_AT_S && ui.mode == MODE_HOME) {
        evolve();
    }
    if (ui.mode == MODE_HOME && (ui.chaos >= 230u || (pet.happiness < 35u && (rnd() & 3u) == 0u)))
        start_tantrum();                 /* 100 % chaos, or a grumpy pet: the loop runs away */
    gremlin_check();
    seq_update();
    pet_dirty = 1;
    ui.redraw = 1;
}

static void hatch(void)
{
    uint32_t i;
    uint8_t theme = pet.theme;
    pet_defaults();
    pet.theme = theme;
    pet.hatched = 1;
    pet.engine = ui.egg;
    pet.preset = ui.egg_preset;
    pet.fur = (uint8_t)(ui.egg * PV_PRESETS + ui.egg_preset);
    pet.stage = STAGE_BABY;
    pet.session_day = 1;
    for (i = 0; i < 7u && SPECIES[ui.egg][i]; i++) pet.name[i] = SPECIES[ui.egg][i];
    ui.mode = MODE_HOME;
    post(EV_SPECIES, pet.engine, pet.preset);
    pet_save();
    seq_update();
    pet_seq_inspire_now(&seq);           /* its first song */
    app_say("IT HATCHED!", SPECIES_LINE[pet.engine]);
}

/* ------------------------------------------------------------------ input --- */
static int32_t key_note(uint32_t k) { return clamp(PET_KEY_LOWEST_NOTE + (int32_t)k + 12 * ui.octave, 0, 127); }

static void habits_on_key(int32_t note, uint32_t held_now)
{
    int32_t iv = ui.last_note >= 0 ? note - ui.last_note : 0;
    uint32_t n = 0, k;
    for (k = 0; k < NKEYS; k++) n += held_now >> k & 1u;
    if (n >= 3u) habit(H_JAZZ, (ui.day_mode == PET_MODE_DORIAN || ui.day_mode == PET_MODE_MIXOLYDIAN) ? 2u : 1u);
    if (ui.last_on_at && ui.now - ui.last_on_at < 130u) habit(H_CHIP, 1);         /* fast runs: arps */
    if ((iv == 7 || iv == -7 || iv == 5 || iv == -5) && ui.day_mode != PET_MODE_PHRYGIAN && ui.day_mode != PET_MODE_LOCRIAN)
        habit(H_FOLK, 1);                                                           /* open fifths and fourths */
    if (pet.sickness >= 50u && pet_music_note_in_mode((uint8_t)note, ui.day_root, PET_MODE_PHRYGIAN)) habit(H_METAL, 1);
    if (seq.st_singing) habit(H_VELVET, 1);                                         /* singing together */
}

static void key_down(uint32_t k, uint32_t held_now)
{
    int32_t note = key_note(k);
    ui.key_at[k] = ui.now;
    if (ui.mode == MODE_SLEEP) {         /* a high key wakes it; low keys keep the lullaby going */
        if (note >= 60) wake();
    }
    post(EV_ON, (uint32_t)note, 100u);
    pet_seq_user_activity(&seq);         /* the accompaniment lock: its melody holds still under yours */
    ui.look_x = ((float)k - 13.0f) / 13.0f;   /* it looks at the key you play */
    ui.look_y = 0.6f;
    habits_on_key(note, held_now);
    /* the lullaby: slow, low, legato */
    if (note < 60 && ui.last_note >= 0 && ui.last_note < 60 && ui.now - ui.last_on_at >= 350u &&
        ((ui.keys >> ui.last_key & 1u) || ui.now - ui.last_off_at < 150u))   /* still held (legato), or just let go */
        ui.lull++;
    else
        ui.lull = note < 60 ? 1u : 0u;
    ui.last_note = note;
    ui.last_key = k;
    ui.last_on_at = ui.now;
    switch (ui.mode) {
    case MODE_FEED: feed_note((uint32_t)note); break;
    case MODE_DINER: diner_note((uint32_t)note, k); break;
    case MODE_HURDLE: hurdle_key(1); break;
    case MODE_TANTRUM: tantrum_tap(); break;
    case MODE_BOUNCE:
        if (!ui.first_key_set) { ui.first_key_set = 1; ui.first_key = note; }
        else if (note != ui.first_key) bounce_answer(note > ui.first_key);
        break;
    case MODE_HOME: {
        uint32_t g;
        for (g = 0; g < ui.gremlins; g++)    /* the gremlin's drone, matched by ear (unison or octave): pop */
            if ((uint32_t)note % 12u == ui.gremlin_note[g]) {
                ui.gremlin_note[g] = ui.gremlin_note[ui.gremlins - 1u];
                pop_gremlin("MATCHED BY EAR");
                break;
            }
        if (pet_music_note_in_mode((uint8_t)note, ui.day_root, (PetMode)ui.day_mode) && (rnd() & 7u) == 0u)
            pet.happiness = stat_add(pet.happiness, 1);
        if (ui.lull >= 4u) fall_asleep("A LULLABY");
        break;
    }
    default: break;
    }
}

static void key_up(uint32_t k)
{
    uint32_t held = ui.now - ui.key_at[k];
    post(EV_OFF, (uint32_t)key_note(k), 0);
    if (held >= 1500u) habit(H_AMBIENT, 2);  /* long pads */
    ui.last_off_at = ui.now;
    ui.last_note_dur = held;
    if (ui.mode == MODE_HURDLE) hurdle_key(0);
}

static void turned(uint32_t enc, int32_t d)
{
    char t[24];
    ui.look_x = d > 0 ? 0.8f : -0.8f;
    ui.look_y = -0.3f;
    if (pet.engine == ENGINE_SPLINE_WT) ui.stretch = 0.25f;   /* Spline stretches when startled */
    if (ui.mode == MODE_SLEEP) wake();
    if (ui.mode == MODE_HATCH && enc == EN_SELECT && (ui.btn >> B_SEL & 1u)) {
        pet.theme = (uint8_t)((pet.theme + art_count() + (d > 0 ? 1u : art_count() - 1u)) % art_count());
        art_select(pet.theme);
        app_say("THEME", art_name(pet.theme));
        return;
    }
    if (ui.mode == MODE_HATCH) {
        if (enc == EN_SELECT) {
            ui.egg = (uint8_t)((ui.egg + ENGINE_COUNT + (d > 0 ? 1u : ENGINE_COUNT - 1u)) % ENGINE_COUNT);
            ui.egg_preset = 0;
            post(EV_SPECIES, ui.egg, 0);
            app_say(SPECIES[ui.egg], SPECIES_LINE[ui.egg]);
        } else if (enc == EN_PRESET) {
            ui.egg_preset = (uint8_t)((ui.egg_preset + PV_PRESETS + (d > 0 ? 1u : PV_PRESETS - 1u)) % PV_PRESETS);
            post(EV_SPECIES, ui.egg, ui.egg_preset);
            app_say("PRESET DNA", pv_preset_name(ui.egg, ui.egg_preset));
        }
        return;
    }
    if (ui.mode == MODE_BOUNCE) { bounce_answer(d > 0); return; }
    switch (enc) {
    case EN_SELECT:                      /* the town: visit its rooms; SEL + SELECT: the theme pack */
        if (ui.btn >> B_SEL & 1u) {
            pet.theme = (uint8_t)((pet.theme + art_count() + (d > 0 ? 1u : art_count() - 1u)) % art_count());
            art_select(pet.theme);
            pet_dirty = 1;
            app_say("THEME", art_name(pet.theme));
            break;
        }
        pet.room = (uint8_t)((pet.room + 8u + (d > 0 ? 1u : 7u)) % 8u);
        pet_dirty = 1;
        app_say("ROOM", ROOM_NAME[pet.room]);
        break;
    case EN_PRESET:                      /* the voice: Preset DNA */
        pet.preset = (uint8_t)((pet.preset + PV_PRESETS + (d > 0 ? 1u : PV_PRESETS - 1u)) % PV_PRESETS);
        post(EV_SPECIES, pet.engine, pet.preset);
        pet_dirty = 1;
        app_say("VOICE", pv_preset_name(pet.engine, pet.preset));
        break;
    case EN_ALGO:
        ui.bpm = (uint16_t)clamp(ui.bpm + d * 2, 50, 200);
        int_text(ui.bpm, t);
        text_cat(t, " BPM");
        app_say("TEMPO", t);
        break;
    case EN_K1:
        ui.chaos = (uint8_t)clamp(ui.chaos + d * 8, 0, 255);
        ui.knob_turns += d < 0 ? -d : d;
        int_text(ui.chaos * 100 / 255, t);
        text_cat(t, ui.chaos >= 230u ? "% (WATCH OUT)" : "%");
        app_say("MUTATION", t);
        break;
    case EN_K2:                          /* the high-pass sweep: Bellows inflates, gremlins pop */
        ui.inflate = fm_clampf(ui.inflate + (float)d * 0.04f, -0.25f, 0.3f);
        ui.knob_turns += d < 0 ? -d : d;
        if (d > 0 && ui.gremlins && (ui.sweep += d) >= 8) {
            ui.sweep = 0;
            pop_gremlin("SWEPT AWAY");
        }
        break;
    case EN_K3:                          /* preview: the Sickness */
        pet.sickness = stat_add(pet.sickness, d * 4);
        pet_dirty = 1;
        int_text(pet.sickness, t);
        app_say(pet.sickness >= 75 ? "OVERLORD" : pet.sickness >= 50 ? "THRASH" : pet.sickness >= 25 ? "GRUNGE" : "COZY",
                t);
        break;
    case EN_K4:                          /* preview: the adult personas' music (an adult is what it is) */
        if (pet.stage == STAGE_ADULT) { app_say("ALL GROWN UP", PERSONA[pet.persona]); break; }
        ui.persona_preview = (uint8_t)((ui.persona_preview + GENRE_COUNT + (d > 0 ? 1u : GENRE_COUNT - 1u)) % GENRE_COUNT);
        app_say("PERSONA PREVIEW", PERSONA[ui.persona_preview]);
        break;
    default: break;
    }
    if (ui.knob_turns >= 4) { habit(H_DJ, 1); ui.knob_turns = 0; }
    seq_update();
}

static void pressed(uint32_t b)
{
    if (ui.mode == MODE_HATCH) {
        if (b == B_PLAY || b == B_SAVE) hatch();
        return;
    }
    if (ui.mode == MODE_SLEEP && b != B_SAVE) { wake(); return; }
    if (busy() && ui.mode != MODE_SLEEP && b != B_OCTDN && b != B_OCTUP && b != B_SEL) {
        if (b == B_HOME || b == B_ENV || b == B_LFO || b == B_REC) {   /* the activity's own button, or HOME: leave */
            go_home();
            app_say("MAYBE LATER", "");
        }
        return;
    }
    switch (b) {
    case B_PLAY:
        pet_seq_inspire_now(&seq);
        app_say("SING!", "A STRIKE OF INSPIRATION");
        break;
    case B_SEQ:
        ui.duet = (uint8_t)!ui.duet;
        app_say("DUET", ui.duet ? "ON: IT SINGS ALONG" : "OFF");
        break;
    case B_ENV: start_feed(); break;
    case B_LFO: start_bounce(); break;
    case B_REC: start_hurdles(); break;
    case B_ARP: {                        /* ring a friend from town (the others), or say goodbye */
        uint32_t next = ui.visitor;
        do next = (next + 1u) % (ENGINE_COUNT + 1u); while (next == pet.engine + 1u);
        ui.visitor = (uint8_t)next;
        ui.door = 1.0f;
        post(EV_VISITOR, next ? next - 1u : ENGINE_COUNT, 0);
        if (next) {
            pet.friends_met |= (uint8_t)(1u << (next - 1u));
            pet_dirty = 1;
            if (next == ENGINE_THUMP_DRUM + 1u) { post(EV_DRUM, 38u, 110u); post(EV_DRUM, 37u, 90u); }   /* a fill */
            else { post(EV_HOLD_ON, 76u, 70u); post(EV_HOLD_ON, 83u, 60u); post(EV_HOLD_OFF, 76u, 0); post(EV_HOLD_OFF, 83u, 0); }
            app_say("DING DONG!", SPECIES[next - 1u]);
        } else {
            app_say("SEE YOU", "AROUND TOWN");
        }
        break;
    }
    case B_FX:
        ui.frenzy = (uint8_t)!ui.frenzy;
        habit(H_DJ, 2);
        app_say("FRENZY", ui.frenzy ? "EUCLIDEAN" : "FOUR ON THE FLOOR");
        break;
    case B_GLO:
        pet.musician = (uint8_t)!pet.musician;
        pet_dirty = 1;
        app_say("MUSICIAN MODE", pet.musician ? "ON: NO HINTS" : "OFF: KEYS LIT");
        break;
    case B_SAVE:                         /* Tuck In: saved, and it sleeps until you play up high */
        if (ui.mode == MODE_SLEEP) { wake(); break; }
        if (pet_save() == 0) fall_asleep("TUCKED IN");
        else app_say("SAVE", "FAILED");
        break;
    case B_OCTDN: case B_OCTUP:
        ui.octave = (int8_t)clamp(ui.octave + (b == B_OCTUP ? 1 : -1), -2, 2);
        pet.octave_plus2 = (uint8_t)(ui.octave + 2);
        app_say("OCTAVE", ui.octave == 0 ? "0" : ui.octave > 0 ? (ui.octave > 1 ? "+2" : "+1") : (ui.octave < -1 ? "-2" : "-1"));
        break;
    case B_HOME: {
        char t[28] = "";
        text_cat(t, NOTE_NAME[ui.day_root]);
        text_cat(t, " ");
        text_cat(t, MODE_NAME[ui.day_mode]);
        app_say("KEY OF THE DAY", t);
        break;
    }
    case B_EDIT:                         /* SEL + EDIT: Fresh Start (a new egg) */
        if (ui.btn >> B_SEL & 1u) {
            post(EV_ALL_OFF, 0, 0);
            pet_defaults();
            pet.session_day = 1;
            ui.mode = MODE_HATCH;
            ui.visitor = ui.duet = 0;
            pet_save();
            seq_update();
            app_say("FRESH START", "CHOOSE AN EGG");
        } else {
            char t[28] = "";
            text_set(t, pet.stage == STAGE_ADULT ? PERSONA[pet.persona] : pet.stage == STAGE_TEEN ? "TEEN" : "BABY");
            app_say(SPECIES[pet.engine], t);
        }
        break;
    default: break;
    }
    seq_update();
}

static void input(void)
{
    uint32_t keys = plat_keys(), btn = plat_buttons(), k, prev;
    int32_t d;
    ui.now = plat_ms();
    for (k = 0; k < NKEYS; k++) {
        uint32_t bit = 1u << k;
        if ((keys & bit) && !(ui.keys & bit)) key_down(k, keys);
        else if (!(keys & bit) && (ui.keys & bit)) key_up(k);
    }
    if (keys != ui.keys) ui.redraw = 1;
    ui.keys = keys;
    prev = ui.btn;
    ui.btn = btn;                        /* (pressed reads SEL held from it) */
    for (k = 0; k < NB; k++)
        if ((btn >> k & 1u) && !(prev >> k & 1u)) pressed(k);
    for (k = 0; k < NE; k++)
        if ((d = plat_enc((int)k)) != 0) turned(k, d);
}

void app_input_only(void) { input(); }

/* ------------------------------------------------------------------ lights --- */
static int32_t note_key(int32_t note)    /* the key a note sits on, -1 off the bed */
{
    int32_t k = note - PET_KEY_LOWEST_NOTE - 12 * ui.octave;
    return k >= 0 && k < NKEYS ? k : -1;
}

static void lights(void)
{
    uint32_t lit = ui.keys, dim = 0, b = 0, dimb = 0;
    int32_t s = sung_note, k;
    switch (ui.mode) {
    case MODE_FEED: if (!pet.musician) dim = pet_music_key_led_mask(ui.day_root, (PetMode)FOODS[ui.food].mode); break;
    case MODE_DINER: if (!pet.musician) dim = pet_music_key_led_mask(ui.day_root, (PetMode)ui.day_mode) & ~0xFFFu; break;
    case MODE_HOME: if (!pet.musician) dim = pet_music_key_led_mask(seq.st_root_pc, (PetMode)seq.st_mode); break;
    case MODE_HURDLE: {                  /* the whole bed flashes on the beat */
        int32_t off = (int32_t)(ui.now - ui.beat0), p = (int32_t)ui.period, e = off - ((off + p / 2) / p) * p;
        if (off > -p / 2 && off < (int32_t)HURDLES * p && e > -70 && e < 70) lit |= (1u << NKEYS) - 1u;
        break;
    }
    case MODE_TANTRUM: if ((ui.anim / 4u) & 1u) dim = (1u << NKEYS) - 1u; break;
    default: break;
    }
    if (s >= 0 && (k = note_key(s)) >= 0 && !pet.musician && ui.mode != MODE_BOUNCE)
        lit |= 1u << k;                  /* the note it sings now (not in Contour Bounce: that's by ear) */
    if (ui.mode == MODE_HATCH) {
        dimb = 1u << B_PLAY;
        b = (ui.now / 500u & 1u) ? 1u << B_PLAY : 0u;
    } else if (ui.mode == MODE_SLEEP) {
        dimb = 1u << B_SAVE;
    } else {
        dimb = 1u << B_PLAY | 1u << B_ENV | 1u << B_LFO | 1u << B_REC | 1u << B_ARP | 1u << B_SEQ | 1u << B_FX |
               1u << B_GLO | 1u << B_SAVE | 1u << B_HOME;
        b = (ui.duet ? 1u << B_SEQ : 0u) | (ui.visitor ? 1u << B_ARP : 0u) | (ui.frenzy ? 1u << B_FX : 0u) |
            (ui.mode == MODE_FEED || ui.mode == MODE_DINER ? 1u << B_ENV : 0u) | (ui.mode == MODE_BOUNCE ? 1u << B_LFO : 0u) |
            (ui.mode == MODE_HURDLE ? 1u << B_REC : 0u) | (seq.st_singing ? LED_PLAY_GREEN : 0u) |
            (pet_dirty ? 1u << B_SAVE : 0u) | (pet.musician ? 1u << B_GLO : 0u);
    }
    plat_lights(b, lit, dimb, dim, 1);
}

/* ------------------------------------------------------------------ drawing --- */
#include "pet_draw.h"

void app_ui_init(void)
{
    art_init();                          /* the theme packs (the resource region), or none: placeholders */
    art_select(pet.theme);
    lcd_fill(0, 0, 240, 240, C_BLACK);
    ui.redraw = 1;
    ui.tick_at = plat_ms() + TICK_MS;
    gremlin_check();
}

void app_frame(void)
{
    static uint32_t last_draw;
    uint32_t m;
    input();
    ann_tick(ui.now);
    if (ui.mode != MODE_HATCH && (int32_t)(ui.now - ui.tick_at) >= 0) {
        ui.tick_at = ui.now + TICK_MS;
        life_tick();
    }
    switch (ui.mode) {
    case MODE_BOUNCE: bounce_step(); break;
    case MODE_HURDLE: hurdle_step(); break;
    case MODE_TANTRUM: tantrum_step(); break;
    default: break;
    }
    m = plat_master();                   /* MASTER turned right down: lights out */
    if (ui.mode == MODE_HOME && m < 300u) {
        if (!ui.quiet_master_at) ui.quiet_master_at = ui.now;
        else if (ui.now - ui.quiet_master_at > 3000u) fall_asleep("THE LIGHTS ARE LOW");
    } else {
        ui.quiet_master_at = 0;
    }
    body_step(ui.now);
    lights();
    plat_backlight(ui.mode == MODE_SLEEP ? PLAT_BACKLIGHT_MIN : PLAT_BACKLIGHT_FULL);   /* dims; the keys stay lit */
    if (ui.msg_until && ui.now >= ui.msg_until) { ui.msg_until = 0; ui.redraw = 1; }
    if (ui.now - last_draw >= 40u) {     /* ~25 frames a second: the creature always moves a little */
        last_draw = ui.now;
        draw();
        ui.redraw = 0;
    }
}

/* ------------------------------------------------------------------ backup over USB --- */
int app_backup_playing(void) { return 0; }
void app_backup_flush(void) { if (pet.hatched) pet_save(); }   /* a backup starts: the pet as it is now */
void app_backup_hold(int on) { backup_held = (uint8_t)(on != 0); }
void app_backup_restored(void)           /* a pet from a backup: it walks in */
{
    pet_load();
    art_select(pet.theme);
    ui.mode = pet.hatched ? MODE_HOME : MODE_HATCH;
    post(EV_SPECIES, pet.engine, pet.preset);
    seq_update();
    ui.redraw = 1;
    app_say("RESTORED", SPECIES[pet.engine]);
}

#ifdef PLAT_HOST
int app_expect(const char *what, int *got)
{
    if (!strcmp(what, "hatched")) *got = pet.hatched;
    else if (!strcmp(what, "engine")) *got = pet.engine;
    else if (!strcmp(what, "preset")) *got = pet.preset;
    else if (!strcmp(what, "mode")) *got = ui.mode;
    else if (!strcmp(what, "hunger")) *got = pet.hunger;
    else if (!strcmp(what, "happiness")) *got = pet.happiness;
    else if (!strcmp(what, "sickness")) *got = pet.sickness;
    else if (!strcmp(what, "gremlins")) *got = ui.gremlins;
    else if (!strcmp(what, "singing")) *got = seq.st_singing;
    else if (!strcmp(what, "locked")) *got = seq.st_locked;
    else if (!strcmp(what, "visitor")) *got = ui.visitor;
    else if (!strcmp(what, "day")) *got = pet.session_day;
    else if (!strcmp(what, "stage")) *got = pet.stage;
    else if (!strcmp(what, "persona")) *got = pet.persona;
    else if (!strcmp(what, "souvenirs")) *got = pet.souvenirs;
    else if (!strcmp(what, "bpm")) *got = ui.bpm;
    else if (!strcmp(what, "themes")) *got = (int)art_count();
    else if (!strcmp(what, "theme")) *got = pet.theme;
    else if (!strcmp(what, "bounce_score")) *got = ui.score;
    else if (!strcmp(what, "bounce_round")) *got = ui.round;
    else if (!strcmp(what, "hurdle_hits")) *got = ui.hits;
    else if (!strncmp(what, "habit", 5)) *got = pet.habit[atoi(what + 5) % 7];
    else return 0;
    return 1;
}
#endif
