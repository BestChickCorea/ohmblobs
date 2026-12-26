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
#include "pet_config.h"
#include "pet_gfx.h"

#define SR 44117.647f                    /* the FM-1's measured rate (fm1-dev wiki: Audio Output) */

/* The pet clock. The FM-1 has no clock of its own, so the pet keeps one that runs while it is switched on: everything
 * it does is counted per pet-hour and per pet-day (meals a day, games an hour, events by the time of day). Asleep at
 * night, the clock runs four times as fast until the morning. Prototype pacing: a pet-hour is 30 s, a pet-day 12 min. */
#define PET_HOUR_MS hour_ms()          /* the setting: QUICK 30 s (the prototype's), RELAXED 5 min, REAL TIME 1 h */
#define PET_MIN_MS (PET_HOUR_MS / 60u)
static uint32_t hour_ms(void);
#define WAKE_HOUR 7u                     /* asleep at night: it wakes at 7 */
#define TEEN_AT_H 16u                    /* a teen after 16 pet-hours of life */
#define ADULT_AT_H 40u                   /* an adult (an evolution) after 40 */
#define MEALS_A_DAY 3u                   /* more than that in one pet-day: stuffed */

/* ------------------------------------------------------------------ the pet's record (OBJ_PET) --- */
#define PET_MAGIC 0x31544753u            /* "SGT1" (a file tag, kept whatever the firmware is called) */
#define PET_VERSION 4u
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
    uint8_t awards_life;                 /* awards earned while this pet was yours (the hall of fame) */
    uint16_t clock_min;                  /* the pet clock: the minute of its day, 0..1439 (version 3) */
    uint16_t age_h;                      /* its age in pet-hours */
    uint8_t meals_today, games_hour;     /* per pet-day, per pet-hour: what it has had (games: a bit each) */
    int8_t voice;                        /* its talking voice, -6..+6 semitones (SEL + KNOB 2), version 4 */
    uint8_t weather, fur_look;           /* outside: clear, fog, rain, snow (KNOB 3); its colour, 0 its own (KNOB 1) */
    uint8_t rsv;
} pet_save_t;
#define PET_SIZE_V1 52u                  /* a version 1 record: everything before theme */
#define PET_SIZE_V2 56u                  /* version 2: before the clock */
PET_STATIC_ASSERT(sizeof(pet_save_t) == 64, pet_record_is_64_bytes);
enum { H_JAZZ, H_METAL, H_DJ, H_FOLK, H_AMBIENT, H_CHIP, H_VELVET };   /* habit i -> persona i + 1 (GENRE_*) */

static pet_save_t pet;
static uint8_t pet_dirty;

/* ------------------------------------------------------------------ your records (OBJ_RECORDS) --- */
/* Yours, not the pet's: kept through a Fresh Start. Awards, what they unlock, personal bests, the hall of fame. */
#define REC_MAGIC 0x31524753u            /* "SGR1" */
#define REC_VERSION 1u
#define HOF_N 8u
typedef struct {                         /* a pet that came before (the hall of fame), 16 bytes */
    char name[8];
    uint8_t species, persona, stage, awards;
    uint16_t days, score;
} hof_t;
typedef struct {
    uint32_t magic;
    uint8_t version, inst, harmony, hof_n;   /* inst: what your keys play (pv_player); harmony: the duet's interval */
    uint32_t awards;                     /* A_* bits */
    uint32_t notes;                      /* notes you've played, all time */
    uint16_t meals, diners, gremlins, bounces, hurdles, pets, duet_s, lullabies;
    uint8_t best_bounce, best_hurdles, best_meal, dishes;   /* dishes: Modal Cooking's four, a bit each */
    uint8_t rooms, species_adult, personas, best_gold;     /* masks: rooms, species and personas raised; gold stars in a game */
    uint16_t best_days, best_score;
    hof_t hof[HOF_N];
    uint8_t sandbox, pace, echo, tone;   /* the settings (0.7.0): Sandbox mode, pet time, the echo, your tone */
    int8_t friend_voice[4];              /* each friend's talking voice, -6..+6 (SEL + KNOB 3), 0.8.0 */
    uint8_t friend_look[4];              /* each friend's colour, 0 its own (KNOB 4) */
    uint8_t musician, mixhelp, band_s, birds;     /* 0.14.0: Musician mode (a setting now), the mix helper; band_s: Bandleader seconds; birds: the ones you've called (0.17.0) */
    uint16_t snd_edited, rec_pad2;       /* which of the 16 Preset DNAs you've edited (a bit each) */
    uint8_t snd[ENGINE_COUNT * PV_PRESETS][PV_K_COUNT];   /* your edits: each one's knobs (SEL + GLO) */
    uint8_t mix_edited, mixk[PV_M_COUNT], rec_pad3;        /* 0.14.1: the mix's knobs, if you've changed them */
    uint32_t awards_hi;                  /* 0.16.0: awards 32 and up */
    uint16_t clock_seen, rec_pad4;       /* 0.18.0: the Town Clock's stations you've hopped to (a bit each) */
    uint8_t big_text, calm, cues, rec_pad5;   /* 0.19.0: Large Text, Calm Motion, Cue Volume (0 off .. 3 full) */
} rec_t;
#define REC_SIZE_V1 172u                 /* before the settings */
#define REC_SIZE_V2 176u                 /* before the friends' voices */
#define REC_SIZE_V3 184u                 /* before Musician mode, the mix helper and your sound edits */
#define REC_SIZE_V4 352u                 /* before the mix's knobs */
#define REC_SIZE_V5 364u                 /* before awards 32 and up */
#define REC_SIZE_V6 368u                 /* before the Town Clock */
PET_STATIC_ASSERT(sizeof(rec_t) <= 512, records_fit);
PET_STATIC_ASSERT(REC_SIZE_V4 == REC_SIZE_V3 + 8u + ENGINE_COUNT * PV_PRESETS * PV_K_COUNT, records_sound_at_the_end);
PET_STATIC_ASSERT(REC_SIZE_V5 == REC_SIZE_V4 + 2u + PV_M_COUNT, records_mix_at_the_end);
PET_STATIC_ASSERT(REC_SIZE_V6 == REC_SIZE_V5 + 4u, records_awards_hi_at_the_end);
#define REC_SIZE_V7 372u                 /* before Large Text, Calm Motion and Cue Volume */
PET_STATIC_ASSERT(REC_SIZE_V7 == REC_SIZE_V6 + 4u, records_clock_at_the_end);
PET_STATIC_ASSERT(sizeof(rec_t) == REC_SIZE_V7 + 4u, records_access_at_the_end);
static rec_t rec;
static uint8_t rec_dirty;

enum { A_HATCH, A_MEAL, A_GOURMET, A_CHEF, A_BY_HEART, A_EARS, A_PITCH, A_HOPPER, A_SWEEP, A_GROUNDED, A_EAR_POP,
       A_GHOST, A_LULLABY, A_NEIGHBOUR, A_REGULAR, A_SOUVENIR, A_DUET, A_NOTES1K, A_NOTES10K, A_EXPLORER, A_TEEN,
       A_ADULT, A_OVERLORD, A_GENRES, A_COLLECTOR, A_WEEK, A_BIRDSONG, A_PEN_PAL, A_SILVER, A_GOLD,
       A_SMOOTH, A_TRADING, A_BANDLEADER, A_WALK, A_SANDWICH, A_BIRDER,
       A_FULL_CIRCLE, A_PIVOT, A_COUNT };
typedef struct { const char *name, *how; uint8_t unlock; } award_t;   /* unlock: an instrument, 0xFF none */
static const award_t AWARDS[A_COUNT] = {
    {"HATCHLING", "HATCH AN EGG", 0xFF},
    {"FIRST MEAL", "COOK A MODAL MEAL", 0xFF},
    {"GOURMET", "A MEAL AT 100% TASTE", 0xFF},
    {"MODE CHEF", "COOK ALL FOUR DISHES", 0xFF},
    {"BY HEART", "A MEAL IN MUSICIAN MODE", 0xFF},
    {"GOOD EARS", "CONTOUR BOUNCE: 5 OF 6", 2},
    {"PERFECT PITCH", "CONTOUR BOUNCE: 6 OF 6", 0xFF},
    {"HOPPER", "RHYTHM HURDLES: 10 OF 12", 4},
    {"CLEAN SWEEP", "RHYTHM HURDLES: 12 OF 12", 0xFF},
    {"GROUNDED", "CALM A TEMPO TANTRUM", 0xFF},
    {"BY EAR", "MATCH A GREMLIN'S NOTE", 0xFF},
    {"GHOSTBUSTER", "POP 10 GREMLINS", 0xFF},
    {"LULLABY", "SING IT TO SLEEP", 3},
    {"GOOD NEIGHBOUR", "MEET EVERY FRIEND", 5},
    {"DINER REGULAR", "5 HANGOUTS AT THE DINER", 0xFF},
    {"SOUVENIR", "A PATCH FROM THE DINER", 0xFF},
    {"DUETTIST", "2 MINUTES OF DUET", 0xFF},
    {"1,000 NOTES", "PLAY 1,000 NOTES", 6},
    {"10,000 NOTES", "PLAY 10,000 NOTES", 0xFF},
    {"EXPLORER", "VISIT ALL 8 ROOMS", 0xFF},
    {"TEENAGER", "RAISE A TEEN", 0xFF},
    {"ALL GROWN UP", "RAISE AN ADULT: PLAY ITS VOICE", 0xFF},
    {"OVERLORD", "A BLACK METAL ADULT", 0xFF},
    {"GENRE HOPPER", "RAISE 4 DIFFERENT ADULTS", 0xFF},
    {"COLLECTOR", "RAISE EVERY SPECIES", 0xFF},
    {"SEVEN DAYS", "A PET'S 7TH DAY", 0xFF},
    {"BIRDSONG", "ECHO A BIRD'S (OR OWL'S) CALL", 0xFF},
    {"PEN PAL", "ANSWER A POSTCARD IN ITS MODE", 0xFF},
    {"SILVER STAR", "BOUNCE: PLAY THE EXACT INTERVAL", 0xFF},
    {"GOLDEN EAR", "BOUNCE: PLAY BOTH NOTES EXACTLY", 0xFF},
    {"SMOOTH LANDING", "STEP FROM A TENSION NOTE INTO THE CHORD", 0xFF},
    {"TRADING FOURS", "TRADE 4 PHRASES IN A ROW (SEQ: TRADE)", 0xFF},
    {"BANDLEADER", "LEAD IT WITH YOUR CHORDS (SEQ: BANDLEADER)", 0xFF},
    {"OUT FOR A WALK", "WALK IT HOME (SEL + ENV)", 0xFF},
    {"CHORD SANDWICH", "5 OF 6 SANDWICHES (SEL + LFO)", 0xFF},
    {"BIRDER", "CALL ALL SIX BIRDS", 0xFF},
    {"FULL CIRCLE", "VISIT ALL 12 KEYS OF THE TOWN CLOCK", 0xFF},
    {"PIVOT MASTER", "BRIDGE INTO A FRIEND'S KEY", 0xFF},
};
#define INST_FREE 0x03u                  /* the upright piano and the kalimba: yours from the start */

/* a theme of your own: one file, sent from a computer (the companion's files: app.h APP_FILES), two copies of 16
 * sectors each in the data area just above the built-in art (APP_RES_BASE + 32 sectors) */
static const plat_file_t USER_THEME = {0xB7000u, 0xC7000u, 16u * 0x1000u};
static const uint8_t *app_user_theme(uint32_t *len)   /* (pet_art.h art_init) */
{
    int n = plat_file_size(&USER_THEME);
    *len = n > 0 ? (uint32_t)n : 0u;
    return n > 0 ? plat_file_data(&USER_THEME) : 0;
}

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
enum { EV_ON, EV_OFF, EV_DRUM, EV_SPECIES, EV_ALL_OFF, EV_PET_ON, EV_PET_OFF, EV_HOLD_ON, EV_HOLD_OFF, EV_VISITOR,
       EV_PLAYER, EV_BIRD_ON, EV_BIRD_OFF, EV_RAIN, EV_TALK, EV_ECHO, EV_TONE, EV_LANE_OFF };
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

PET_RAM_FUNC static uint8_t scale_up(uint8_t note, uint32_t steps)   /* the note `steps` degrees up, in the mode it sings */
{
    const PetScale *sc = &pet_scales[seq.st_mode % PET_MODE_COUNT];
    uint16_t mask = 0;
    uint32_t n = note, i;
    for (i = 0; i < sc->count; i++) mask = (uint16_t)(mask | 1u << ((seq.st_root_pc + sc->semis[i]) % 12u));
    while (steps && n < 120u) {
        n++;
        if ((mask >> (n % 12u)) & 1u) steps--;
    }
    return (uint8_t)n;
}

static volatile uint32_t band_notes, band_in, mel_ons, mel_steps;   /* (tests) Bandleader: its notes, and how many were in your chord */
PET_RAM_FUNC static void seq_emit(void *ctx, const PetSeqEvent *e)
{
    (void)ctx;
    switch (e->type) {
    case PET_EV_NOTE_ON:
        pv_note_on(e->lane, e->note, e->vel);
        if (e->lane == PET_LANE_MELODY) mel_ons++;
        if (e->lane == PET_LANE_MELODY && seq.band_pcs) { band_notes++; band_in += seq.band_pcs >> (e->note % 12u) & 1u; }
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

/* The audio path, from RAM (PET_RAM_FUNC): the cues, the sequencer, the voices, the output. */
PET_INLINE float clamp_r(float x, float lim) { return x > lim ? lim : x < -lim ? -lim : x; }   /* (RAM code: no fm_clampf) */
static uint32_t cue_q8[4] = {0u, 110u, 180u, 256u};   /* Cue Volume: off, quiet, medium, full (x/256) */
static volatile uint32_t mute_blocks;    /* (load shedding: blocks to render as silence after repeated late ones) */
PET_RAM_FUNC static void audio_block(int32_t *lr, uint32_t n, uint32_t master_q12)
{
    uint32_t done = 0, i;
    float gain = (float)master_q12 / 4096.0f * 6000000.0f;
    while (kring_r != kring_w) {         /* the player's keys and the UI's cues */
        uint32_t m = kring[kring_r % RING], a = (m >> 8) & 0xFFu, b = m >> 16;
        kring_r = kring_r + 1u;
        switch (m & 0xFFu) {
        case EV_ON: pv_note_on(PV_LANE_PLAYER, a, b); break;
        case EV_OFF: pv_note_off(PV_LANE_PLAYER, a); break;
        case EV_DRUM: if (cue_q8[rec.cues & 3u]) pv_drum(a, b * cue_q8[rec.cues & 3u] >> 8); break;   /* the UI's taps: Cue Volume */
        case EV_SPECIES: pv_all_off(); pv_species(a, b); break;
        case EV_PET_ON: pv_note_on(PV_LANE_MELODY, a, b); sung_note = (int32_t)a; break;
        case EV_PET_OFF: pv_note_off(PV_LANE_MELODY, a); sung_note = -1; break;
        case EV_HOLD_ON: pv_note_on(PV_LANE_HARMONY, a, b); break;
        case EV_HOLD_OFF: pv_note_off(PV_LANE_HARMONY, a); break;
        case EV_VISITOR: pv_visitor(a); break;
        case EV_PLAYER: pv_player(a); break;
        case EV_BIRD_ON: pv_note_on(PV_LANE_BIRD, a, b); break;
        case EV_BIRD_OFF: pv_note_off(PV_LANE_BIRD, a); break;
        case EV_RAIN: pv_rain(a); break;
        case EV_TALK: pv_talk(a & 1u, a >> 1, b & 15u, (b >> 4) & 3u, (int32_t)(b >> 6 & 15u) - 8); break;
        case EV_ECHO: pv_echo(a); break;
        case EV_TONE: pv_player_tone(a); break;
        case EV_LANE_OFF: pv_lane_off(a); break;
        default: pv_all_off(); break;
        }
    }
    while (done < n) {
        uint32_t c = n - done > 256u ? 256u : n - done;
        pet_seq_process(&seq, (uint16_t)c, seq_emit, 0);
        pv_render(buf_l, buf_r, c);
        for (i = 0; i < c; i++) {
            gain_now += (gain - gain_now) * 0.004f;          /* MASTER without a click */
            lr[2u * (done + i)] = (int32_t)clamp_r(buf_l[i] * gain_now, 8388000.0f);
            lr[2u * (done + i) + 1u] = (int32_t)clamp_r(buf_r[i] * gain_now, 8388000.0f);
        }
        done += c;
    }
    if (mute_blocks) {                   /* over budget again and again: silence a moment, to catch up */
        mute_blocks--;
        volatile int32_t *z = lr;         /* (volatile: a plain loop could become a call to memset, in flash) */
        for (i = 0; i < 2u * n; i++) z[i] = 0;
    }
}

/* Each block timed (TIMER4, plat_ticks24): its load against the block's own time, a decaying peak kept, and the
 * load shed in the render itself when blocks run long: over 85%, fewer voices and the mix helper bypassed; late
 * (over 100%) six blocks running, everything off and a moment of silence. Quality comes back only in silence. */
static volatile uint32_t load_now, load_peak,   /* (per mille of the block's time) */
                          load_sheds, load_level, load_over, load_late, load_blocks;
void app_render(int32_t *lr, uint32_t n, uint32_t master_q12)
{
    uint32_t t0 = plat_ticks24(), dt, budget, pct;
    PET_FAR(audio_block)(lr, n, master_q12);
    dt = plat_ticks24() - t0;
    budget = n * 544u;                   /* the block's own time: n frames at 44,117.6 Hz, in 24 MHz ticks */
    if (dt > 4000000u) dt = 4000000u;   /* (so dt * 1000 stays in 32 bits: no 64-bit multiply here) */
    pct = budget ? dt * 1000u / budget : 0u;   /* per mille */
    load_now = pct;
    if (pct > load_peak) load_peak = pct;
    else if (load_peak && (++load_blocks & 63u) == 0u) load_peak--;   /* a slow decay (a point every 64 blocks): the recent peak */
    if (pct > 850u) {
        if (++load_over >= 2u && load_level < 2u) {
            load_level++;
            load_sheds++;
            load_over = 0;
            PET_FAR(pv_quality)(load_level);
        }
    } else load_over = 0;
    if (pct > 1000u) {
        if (++load_late >= 6u) {         /* still late: everything off, and a breath of silence */
            load_late = 0;
            PET_FAR(pv_all_off)();
            mute_blocks = 40u;
        }
    } else load_late = 0;
    if (load_level && pct < 500u && PET_FAR(pv_busy)() == 0u) {   /* silence: full quality again */
        load_level = 0;
        PET_FAR(pv_quality)(0);
    }
}

void app_panic(void) { post(EV_ALL_OFF, 0, 0); }

/* ------------------------------------------------------------------ UI state --- */
enum { JAM_OFF, JAM_DUET, JAM_TRADE, JAM_BAND, JAM_COUNT };   /* SEQ: what jamming with it means */
enum { MODE_HATCH, MODE_HOME, MODE_FEED, MODE_DINER, MODE_BOUNCE, MODE_HURDLE, MODE_TANTRUM, MODE_SLEEP, MODE_TROPHY,
       MODE_SETTINGS, MODE_SOUND, MODE_WALK, MODE_SANDWICH, MODE_CLOCK };
static struct {
    uint8_t mode, redraw;
    char msg[2][28];
    uint32_t msg_until, zoom_until;
    char hint[2][40];                    /* the activity's standing instruction (under a caption) */
    uint32_t keys, btn;
    uint32_t rng;
    uint32_t now;
    /* the day */
    uint8_t day_root, day_mode;
    /* the knobs */
    uint16_t bpm;
    uint8_t chaos, jam, frenzy, visitor;           /* jam: SEQ (JAM_*); visitor: 0 none, else SynthEngineType + 1 */
    /* trading phrases (0.16.0): your phrase as you play it, its answer as it plays it */
    uint8_t ph_n, ph_note[8], ph_vel[8], ph_chord, ph_quick;
    uint16_t ph_on[8], ph_len[8];
    uint32_t ph_start, ph_last_off;
    uint8_t ans_n, ans_i, ans_note[32], ans_on[32];
    uint16_t ans_t[32];
    uint32_t ans_start, trade_at, trades, trade_streak;
    uint32_t band_hits[8], band_seen_at;   /* Bandleader: when your last chords began (how busy your comping is) */
    uint8_t band_w;
    /* the Walking Path, Chord Sandwiches, calling birds (0.17.0) */
    uint8_t walk_step, walk_deg[5], walk_armed, walk_miss, sw_round, sw_root, sw_want, sw_score, sw_first, bird_called;
    uint32_t walk_bass, walk_bad_at, sw_next_at, sw_fill_off_at, cb_last_on, cb_last_off;
    uint8_t cb_n, cb_note[6];
    uint16_t cb_t[6];
    float lean;
    /* the Town Clock and Pivot Portals (0.18.0) */
    uint8_t clk_cur, clk_target, clk_round, clk_hops, clk_best, pivot, pivot_key, pivot_force, key_moved;
    uint32_t clk_drone, clk_next_at;
    uint8_t leaning_was;                           /* the leaning at the last pet-hour */
    /* harmony (0.15.0): the chord you hold, the song's chord, the Target Star, the Cadence Cure */
    uint8_t chord_root, chord_q, chord_ok, chord_n_seen, star_pc, star_hit, tense_note;
    uint32_t chord_at, star_at, dom_at, tense_at, tiptoe_until, sparkle_at, sparkle_big, chime_off_at, praise_at;
    uint16_t cure_h;                               /* the pet-hour (+1) of the last Cadence Cure */
    uint8_t react;                                 /* its face for a moment (FACE_*): a meal, an award, a friend */
    uint32_t react_until;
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
    uint8_t bstar[8], silver, gold;                /* each round: 1 missed, 2 right, 3 silver (the interval), 4 gold (the notes) */
    int8_t oct_before;                             /* the keys' octave before the game jumped it */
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
    uint8_t key_sounding[NKEYS];                   /* the note each held key started (the octave may change before it's let go) */
    int32_t last_note;
    uint32_t last_on_at, last_key;
    uint32_t habit_key_at[7];            /* when each style last earned a point from the keys */
    /* the creature's body */
    float squash, stretch, inflate, look_x, look_y, door, diner, shake;
    uint32_t last_kicks, last_snares, blink_at, spikes_until;
    uint32_t anim;
    uint8_t holding[2];                            /* the diner friend's drone notes */
    /* the duet: the harmony it sang for each key */
    uint8_t harm[NKEYS];
    /* listening to you: the corner speaker's notes floating up */
    float bob;
    struct { int16_t x, y; uint8_t age, kind; } fly[8];
    uint8_t fly_w;
    /* things that happen (events_step): the one going on, when the next may */
    uint8_t ev, ev_next_demo, call[3], call_n, call_i, call_phase, auto_visit, req_mode, req_n, req_good, hic;
    uint32_t ev_at, ev_t0, ev_until, visit_until, idle_at, call_t;
    int32_t ev_x;
    float wander, wander_to;
    uint16_t ate_at_h;
    uint8_t flicker, farewells;
    /* talk: a conversation's turns left, whose turn, what each said last (for the bubble) */
    uint8_t chat_turns, chat_who, said[2], chats, songs;
    uint32_t song_at;                    /* something good happened: a song, a moment later (song_soon) */
    uint32_t save_at;                    /* a setting changed (a knob, a theme): saved once you leave it 3 s */
    uint32_t chat_at, mutter_at, said_until[2];
    /* the trophy room */
    uint8_t page, cursor, back_mode;
    uint32_t erase_armed;                          /* settings: Erase everything, armed until then (0: not) */
    uint32_t award_at;                             /* a new award: its badge shines a moment */
    uint8_t award_new;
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
static uint32_t seq_updates;             /* (tests) */
static void seq_update(void)
{
    seq_updates++;
    PetSeqControl c;
    pet_seq_control_defaults(&c);
    c.bpm = ui.bpm;
    c.day_root_pc = ui.key_moved ? ui.pivot_key : ui.day_root;   /* (a pivot into a friend's key, for the visit) */
    c.day_mode = ui.day_mode;
    c.genre = pet.stage == STAGE_ADULT ? pet.persona : ui.persona_preview;
    c.sickness = pet.sickness;
    c.chaos = ui.mode == MODE_TANTRUM ? 255u : ui.chaos;
    c.turing_len = 16;                   /* a phrase of two bars of 8ths, one of 16ths */
    c.growth = pet.stage == STAGE_ADULT ? 2u : (pet.stage == STAGE_TEEN ? 1u : 0u);
    c.run_mode = ui.mode == MODE_TANTRUM ||
                         (ui.mode == MODE_DINER && ui.visitor == ENGINE_THUMP_DRUM + 1u) ||
                         (ui.mode == MODE_HOME && ui.jam == JAM_BAND && seq.band_pcs)   /* you lead: it plays on */
                     ? PET_RUN_CONTINUOUS : PET_RUN_IDLE;
    c.resident = pet.engine;
    c.thump_present = pet.engine == ENGINE_THUMP_DRUM || ui.visitor == ENGINE_THUMP_DRUM + 1u;
    c.frenzy = ui.frenzy || ui.mode == MODE_TANTRUM;
    c.folk_six_eight = (uint8_t)(pet.session_day & 1u);
    c.idle_min_s = busy() ? 3600 : 45;   /* it breaks into song every 45 s to 2 1/2 minutes (talking in between), */
    c.idle_max_s = busy() ? 3600 : 150;  /* and when something good happens (song_soon) */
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
    pet.clock_min = 8u * 60u;            /* a pet hatches at 8 in the morning */
    pet.theme = 1;                       /* the Sketchbook drawing (the placeholders, if no pack is built in) */
    pet.session_day = 1;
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
    if (n == (int)PET_SIZE_V1 || n == (int)PET_SIZE_V2) {   /* an older record: the placeholders; 8 in the morning */
        if (n == (int)PET_SIZE_V1) pet.theme = 0;
        pet.awards_life = n == (int)PET_SIZE_V2 ? pet.awards_life : 0;
        pet.clock_min = 8u * 60u;
        pet.age_h = (uint16_t)(pet.play_seconds * 1000u / PET_HOUR_MS);
        pet.meals_today = pet.games_hour = 0;
        pet.version = PET_VERSION;
    } else if (n != (int)sizeof pet) {
        pet_defaults();
        return;
    }
    if (pet.clock_min >= 1440u) pet.clock_min = 8u * 60u;
    if (pet.version < 4u) {              /* before 0.8.0: the Sketchbook drawing by default; the new looks at zero */
        if (pet.theme == 0u) pet.theme = 1u;
        pet.voice = 0;
        pet.weather = pet.fur_look = pet.rsv = 0;
        pet.version = PET_VERSION;
    }
    if (pet.voice < -6 || pet.voice > 6) pet.voice = 0;
    if (pet.weather > 3u) pet.weather = 0;
    if (pet.fur_look > 5u) pet.fur_look = 0;
    if (pet.magic != PET_MAGIC ||
        pet.engine >= ENGINE_COUNT || pet.preset >= PV_PRESETS || pet.persona >= GENRE_COUNT || pet.room > 7u)
        pet_defaults();
}

static uint8_t backup_held;
/* a computer at the controls (remote.inc): the buttons it holds, when it last spoke, what it changed and hasn't saved */
static uint32_t obr_heard, obr_btn, obr_keys;   /* (and the keys it holds, and the clicks it has turned) */
static int32_t obr_enc[NE];
static uint8_t obr_unsaved_pet, obr_unsaved_rec;
static int obr_holding(void) { return obr_unsaved_pet || obr_unsaved_rec; }
static void obr_tick(uint32_t now);
static int pet_save(void)                /* "Tuck In" and the milestones: the main loop only */
{
    int r;
    if (backup_held) return -1;          /* a backup streams the flash: no saving meanwhile */
    r = plat_store_save(OBJ_PET, &pet, sizeof pet);
    if (r == 0) pet_dirty = 0, obr_unsaved_pet = 0;
    return r;
}

static void rec_settings_defaults(void);
static void rec_defaults(void)
{
    uint32_t i;
    for (i = 0; i < sizeof rec; i++) ((uint8_t *)&rec)[i] = 0;
    rec.magic = REC_MAGIC;
    rec.version = REC_VERSION;
    rec_settings_defaults();
    rec.mixhelp = 1;                     /* (Musician mode off, no sound edits: the zeros) */
    rec.cues = 3;                        /* (Large Text and Calm Motion off) */
}
static void rec_settings_defaults(void)
{
    rec.sandbox = 0;
    rec.pace = 0;
    rec.echo = 57;
    rec.tone = 64;
}
static int rec_was_old;                  /* loaded from before 0.14.0: Musician mode comes from the pet */
static void rec_sound_defaults(void)
{
    rec.musician = 0;
    rec.mixhelp = 1;
    rec.snd_edited = 0;
    rec.mix_edited = 0;
}
static void rec_load(void)
{
    int n = plat_store_load(OBJ_RECORDS, &rec, sizeof rec), i;
    rec_was_old = n == (int)REC_SIZE_V1 || n == (int)REC_SIZE_V2 || n == (int)REC_SIZE_V3;
    if (rec_was_old) rec_sound_defaults();
    if (n == (int)REC_SIZE_V3 || n == (int)REC_SIZE_V4) { rec.mix_edited = 0; n = (int)REC_SIZE_V5; }
    if (n == (int)REC_SIZE_V5) { rec.awards_hi = 0; n = (int)REC_SIZE_V6; }
    if (n == (int)REC_SIZE_V6) { rec.clock_seen = 0; n = (int)REC_SIZE_V7; }
    if (n == (int)REC_SIZE_V7) { rec.big_text = 0; rec.calm = 0; rec.cues = 3; n = (int)sizeof rec; }
    if (n == (int)REC_SIZE_V1) rec_settings_defaults();   /* records from before the settings: kept */
    if (n == (int)REC_SIZE_V1 || n == (int)REC_SIZE_V2)
        for (i = 0; i < 4; i++) { rec.friend_voice[i] = 0; rec.friend_look[i] = 0; }
    else if (n != (int)sizeof rec) { rec_defaults(); return; }
    for (i = 0; i < 4; i++) {
        if (rec.friend_voice[i] < -6 || rec.friend_voice[i] > 6) rec.friend_voice[i] = 0;
        if (rec.friend_look[i] > 5u) rec.friend_look[i] = 0;
    }
    if (rec.magic != REC_MAGIC || rec.hof_n > HOF_N) rec_defaults();
    if (rec.pace > 2u || rec.echo > 127u || rec.tone > 127u) rec_settings_defaults();
    if (rec.musician > 2u || rec.mixhelp > 1u || rec.mix_edited > 1u) rec_sound_defaults();
}
/* Flash writes only in silence (an erase holds up the interrupts ~17 ms: a click mid-song) or when you ask (SAVE,
 * leaving a settings page, hatching, a backup). Everything else waits here for a quiet moment. */
static uint8_t want_pet_save, want_rec_save;
static uint32_t want_save_since;
static void save_later(int pet_too, int rec_too)
{
    if (!want_pet_save && !want_rec_save) want_save_since = ui.now ? ui.now : 1u;
    want_pet_save |= (uint8_t)(pet_too != 0);
    want_rec_save |= (uint8_t)(rec_too != 0);
}
static int pet_save(void);
static void rec_save(void);
static uint32_t last_key_at;
/* its face: how it's doing (the stats), or for a moment what just happened (face_now; pet_draw.h draws them) */
enum { FACE_CONTENT, FACE_HAPPY, FACE_DELIGHT, FACE_LISTEN, FACE_SAD, FACE_HUNGRY, FACE_GRUMPY, FACE_SLEEPY,
       FACE_SURPRISE, FACE_YUCK, FACE_COUNT };
static void react(uint32_t face, uint32_t ms) { ui.react = (uint8_t)face; ui.react_until = ui.now + ms; }
static void saves_step(void)             /* a quiet moment: no keys for 1.5 s, it isn't singing, no voice sounding */
{
    int quiet;
    if (!want_pet_save && !want_rec_save) return;
    if (obr_holding()) return;           /* (what a computer changed waits for its Save: remote.inc) */
    quiet = !ui.keys && ui.now - last_key_at > 1500u && !seq.st_singing && !ui.ans_n && PET_FAR(pv_busy)() == 0u;
    if (!quiet && ui.now - want_save_since < 600000u) return;   /* (never quiet for 10 minutes: save anyway) */
    if (want_pet_save && pet.hatched) pet_save();
    if (want_rec_save && rec_dirty) rec_save();
    want_pet_save = want_rec_save = 0;
}

static void sound_apply(uint32_t slot)   /* your edits to one Preset DNA, into the voice (or its own, if none) */
{
    uint32_t k, e = slot / PV_PRESETS, p = slot % PV_PRESETS;
    pv_preset_revert(e, p);
    if (rec.snd_edited >> slot & 1u)
        for (k = 0; k < PV_K_COUNT; k++) pv_preset_set(e, p, k, rec.snd[slot][k] > 127u ? 127u : rec.snd[slot][k]);
}
static void sound_apply_all(void)
{
    uint32_t s;
    for (s = 0; s < ENGINE_COUNT * PV_PRESETS; s++) sound_apply(s);
    pv_mix_revert();
    if (rec.mix_edited == 1u)
        for (s = 0; s < PV_M_COUNT; s++) pv_mix_set(s, rec.mixk[s] > 127u ? 127u : rec.mixk[s]);
    pv_mix_help(rec.mixhelp);
    pv_cue_level(rec.cues);
}
static uint32_t hour_ms(void)
{
    static const uint32_t MS[3] = {30000u, 300000u, 3600000u};
    return MS[rec.pace % 3u];
}
static void rec_save(void)
{
    if (backup_held) return;
    if (plat_store_save(OBJ_RECORDS, &rec, sizeof rec) == 0) rec_dirty = 0, obr_unsaved_rec = 0;
}

static uint32_t popcount(uint32_t x) { uint32_t n = 0; while (x) { n += x & 1u; x >>= 1; } return n; }
static int has_award(uint32_t a) { return a < 32u ? (int)(rec.awards >> a & 1u) : (int)(rec.awards_hi >> (a - 32u) & 1u); }

static void say(uint32_t who, uint32_t syl, uint32_t contour);
static void song_soon(uint32_t pct)      /* a happy moment: pct % of the time, it breaks into song shortly */
{
    if (rnd() % 100u < pct && !ui.song_at) ui.song_at = ui.now + 2500u + rnd() % 2000u;
}
static void award(uint32_t a)            /* earned: said, saved, and anything it unlocks */
{
    char t[28] = "";
    if (a >= A_COUNT || has_award(a) || rec.sandbox) return;   /* (Sandbox mode: awards wait) */
    if (a < 32u) rec.awards |= 1u << a;
    else rec.awards_hi |= 1u << (a - 32u);
    if (pet.awards_life < 255u) pet.awards_life++;
    ui.award_new = (uint8_t)a;
    react(FACE_DELIGHT, 2500u);
    say(0, 3, PV_SAY_EXCITED);
    song_soon(100);
    ui.award_at = ui.now ? ui.now : 1u;
    save_later(0, 1);
    if (AWARDS[a].unlock != 0xFFu) {
        text_set(t, "UNLOCKED ");
        text_cat(t, pv_instrument_name(AWARDS[a].unlock));
    } else if (a == A_ADULT) {
        text_set(t, "PLAY ITS VOICE: SEL+PRESETS");
    } else {
        text_set(t, AWARDS[a].how);
    }
    {
        char n[28] = "AWARD: ";
        text_cat(n, AWARDS[a].name);
        app_say(n, t);
    }
}

static int inst_unlocked(uint32_t i)
{
    uint32_t a;
    if (INST_FREE >> i & 1u) return 1;
    for (a = 0; a < A_COUNT; a++)
        if (AWARDS[a].unlock == i && has_award(a)) return 1;
    return 0;
}
static const char *inst_how(uint32_t i)     /* the award that unlocks instrument i */
{
    uint32_t a;
    for (a = 0; a < A_COUNT; a++)
        if (AWARDS[a].unlock == i) return AWARDS[a].how;
    return "";
}

/* what your keys can play, in order: your instruments, its voice, other species' voices you've raised */
static uint32_t sources(uint8_t *out)
{
    uint32_t n = 0, i, e;
    for (i = 0; i < PV_INSTRUMENTS; i++)
        if (inst_unlocked(i)) out[n++] = (uint8_t)i;
    out[n++] = PV_SRC_ITS_VOICE;
    for (e = 0; e < ENGINE_COUNT; e++)
        if (e != pet.engine && (rec.species_adult >> e & 1u))
            for (i = 0; i < PV_PRESETS; i++) out[n++] = (uint8_t)PV_SRC_SPECIES(e, i);
    return n;
}
static void source_name(uint32_t src, char *t)
{
    if (src == PV_SRC_ITS_VOICE) {
        text_set(t, "ITS VOICE");
    } else if (src & 0x80u) {
        text_set(t, SPECIES[(src >> 2) & 3u]);
        text_cat(t, ": ");
        text_cat(t, pv_preset_name((src >> 2) & 3u, src & 3u));
    } else {
        text_set(t, pv_instrument_name(src));
    }
}

static const char *const PAGE_NAME[5] = {"AWARDS", "PERSONAL BESTS", "HALL OF FAME", "INSTRUMENTS", "FIELD GUIDE"};
static void trophy_say(void)             /* the trophy room, read aloud (and captioned): the page, the item */
{
    char t[28] = "";
    if (ui.page == 0) {
        uint32_t a = ui.cursor % A_COUNT;
        text_set(t, AWARDS[a].name);
        text_cat(t, has_award(a) ? ": EARNED" : ": NOT YET");
        app_say(t, AWARDS[a].how);
    } else if (ui.page == 3) {
        uint8_t src[PV_INSTRUMENTS + 1 + 4 * ENGINE_COUNT];
        uint32_t n = sources(src);
        int_text((int32_t)n, t);
        text_cat(t, " TO PLAY: SEL+PRESETS");
        app_say(PAGE_NAME[3], t);
    } else if (ui.page == 4) {
        int_text((int32_t)popcount(rec.birds), t);
        text_cat(t, " OF 6 BIRDS CALLED");
        app_say(PAGE_NAME[4], t);
    } else {
        text_set(t, "TURN SELECT: MORE");
        app_say(PAGE_NAME[ui.page], t);
    }
}

/* ------------------------------------------------------------------ settings (GLO) --- */
enum { SET_SANDBOX, SET_PACE, SET_THEME, SET_MUSICIAN, SET_MIX, SET_BIG, SET_CALM, SET_CUES, SET_SICK, SET_ADULT, SET_ERASE, SET_COUNT };   /* SICK, ADULT: Sandbox mode only */
static uint32_t set_count(void) { return rec.sandbox ? SET_COUNT : SET_COUNT - 2u; }
static uint32_t set_row(uint32_t i)      /* the setting on line i (the previews only in Sandbox mode; Erase last) */
{
    if (i >= set_count()) i = set_count() - 1u;
    return !rec.sandbox && i >= SET_SICK ? SET_ERASE : i;
}
static void chime(void);
static const char *const CUE_NAME[4] = {"OFF", "QUIET", "MEDIUM", "FULL"};
static const char *const PACE_NAME[3] = {"QUICK: 30 S AN HOUR", "RELAXED: 5 MIN AN HOUR", "REAL TIME"};
static void setting_say(void)
{
    switch (set_row(ui.cursor)) {
    case SET_SANDBOX:
        app_say(rec.sandbox ? "SANDBOX: ON" : "SANDBOX: OFF",
                rec.sandbox ? "PREVIEWS BELOW; NO AWARDS" : "THE PET GROWS ON ITS OWN");
        break;
    case SET_PACE: app_say("PET TIME", PACE_NAME[rec.pace % 3u]); break;
    case SET_MUSICIAN: app_say(rec.musician == 1u ? "MUSICIAN MODE: DARK" : rec.musician == 2u ? "MUSICIAN MODE: SOFT" : "MUSICIAN MODE: OFF",
                               rec.musician == 1u ? "NO KEYS LIT: ALL BY EAR" : rec.musician == 2u ? "ONLY HOME'S KEYS GLOW" : "KEYS LIT: THE NOTES TO PLAY"); break;
    case SET_MIX: app_say(rec.mixhelp ? "MIX HELPER: ON" : "MIX HELPER: OFF", rec.mixhelp ? "EVEN, SOFTER, YOU ON TOP" : "RAW: AS THE ENGINES MAKE IT"); break;
    case SET_BIG: app_say(rec.big_text ? "LARGE TEXT: ON" : "LARGE TEXT: OFF", rec.big_text ? "BIGGER WORDS AT THE BOTTOM" : "KNOBS STILL ZOOM WHILE TURNED"); break;
    case SET_CALM: app_say(rec.calm ? "CALM MOTION: ON" : "CALM MOTION: OFF", rec.calm ? "NO SPARKLES, NODS OR FLICKER" : "EVERYTHING MOVES"); break;
    case SET_CUES: {
        char t[24] = "CUES: ";
        text_cat(t, CUE_NAME[rec.cues & 3u]);
        app_say(t, "CHIMES, TAPS AND CHATTER");
        break;
    }
    case SET_SICK: {
        char t[8];
        int_text(pet.sickness, t);
        app_say(pet.sickness >= 75 ? "PREVIEW: OVERLORD" : pet.sickness >= 50 ? "PREVIEW: THRASH" :
                pet.sickness >= 25 ? "PREVIEW: GRUNGE" : "PREVIEW: COZY", t);
        break;
    }
    case SET_ADULT: app_say("PREVIEW: ADULT", pet.stage == STAGE_ADULT ? "ALL GROWN UP" : PERSONA[ui.persona_preview]); break;
    case SET_ERASE:
        if (ui.erase_armed) app_say("ARE YOU SURE?", "PRESS EDIT TO ERASE IT ALL");
        else app_say("ERASE EVERYTHING", "PET, AWARDS, RECORDS: TURN SELECT");
        break;
    default: app_say("THEME", art_name(pet.theme)); break;
    }
}
static void setting_change(int32_t d)
{
    switch (set_row(ui.cursor)) {
    case SET_SANDBOX:
        rec.sandbox = (uint8_t)!rec.sandbox;
        if (!rec.sandbox) ui.persona_preview = 0;   /* (back to what it really is) */
        break;
    case SET_PACE: rec.pace = (uint8_t)((rec.pace + 3u + (d > 0 ? 1u : 2u)) % 3u); break;
    case SET_MUSICIAN: rec.musician = (uint8_t)(d > 0 ? (rec.musician == 0u ? 2u : rec.musician == 2u ? 1u : 0u)
                                                     : (rec.musician == 0u ? 1u : rec.musician == 1u ? 2u : 0u)); break;   /* OFF, SOFT, DARK */
    case SET_MIX: rec.mixhelp = (uint8_t)!rec.mixhelp; pv_mix_help(rec.mixhelp); break;
    case SET_BIG: rec.big_text = (uint8_t)!rec.big_text; break;
    case SET_CALM: rec.calm = (uint8_t)!rec.calm; break;
    case SET_CUES:
        rec.cues = (uint8_t)clamp((int32_t)(rec.cues & 3u) + (d > 0 ? 1 : -1), 0, 3);
        pv_cue_level(rec.cues);
        rec_dirty = 1;
        setting_say();
        chime();                         /* (how loud it is now) */
        return;
    case SET_SICK: pet.sickness = stat_add(pet.sickness, d * 5); pet_dirty = 1; seq_update(); break;
    case SET_ADULT:
        if (pet.stage != STAGE_ADULT)
            ui.persona_preview = (uint8_t)((ui.persona_preview + GENRE_COUNT + (d > 0 ? 1u : GENRE_COUNT - 1u)) % GENRE_COUNT);
        seq_update();
        break;
    case SET_ERASE:                      /* arms (5 s); EDIT then erases */
        ui.erase_armed = d > 0 ? ui.now + 5000u : 0u;
        if (!ui.erase_armed && d > 0) ui.erase_armed = 1u;
        setting_say();
        return;
    default:
        pet.theme = (uint8_t)((pet.theme + art_count() + (d > 0 ? 1u : art_count() - 1u)) % art_count());
        art_select(pet.theme);
        pet_dirty = 1;
        break;
    }
    rec_dirty = 1;
    setting_say();
}

/* ------------------------------------------------------------------ your sounds (SEL + GLO) --- */
/* Each species' four Preset DNAs, knob by knob; your keys play the one you're editing. PRESETS: which row; SELECT:
 * change it (with SEL held: finely). REVERT: turn SELECT, then EDIT: the preset as it was made. */
#define SND_ROWS (2u + PV_K_COUNT)       /* the sound, its knobs, Revert */
#define MIX_SLOT (ENGINE_COUNT * PV_PRESETS)   /* after the sixteen: the mix's own knobs */
#define SND_SLOTS (MIX_SLOT + 1u)
PET_STATIC_ASSERT((int)PV_M_COUNT == (int)PV_K_COUNT, the_mix_has_as_many_knobs);
static uint8_t snd_slot;
static uint32_t snd_armed;
static int snd_edited_now(void)
{
    return snd_slot == MIX_SLOT ? rec.mix_edited == 1u : (int)(rec.snd_edited >> snd_slot & 1u);
}
static uint32_t snd_knob(uint32_t k)
{
    return snd_slot == MIX_SLOT ? pv_mix_knob(k) : pv_preset_knob(snd_slot / PV_PRESETS, snd_slot % PV_PRESETS, k);
}
static const char *snd_knob_name(uint32_t k)
{
    return snd_slot == MIX_SLOT ? pv_mix_name(k) : pv_knob_name(snd_slot / PV_PRESETS, k);
}
static void sound_say(void)
{
    char t[32] = "";
    uint32_t e = snd_slot / PV_PRESETS, p = snd_slot % PV_PRESETS, row = ui.cursor;
    if (row == 0u) {
        if (snd_slot == MIX_SLOT) text_set(t, "THE MIX: COMPRESSOR, LIMITER");
        else {
            text_set(t, SPECIES[e]);
            text_cat(t, ": ");
            text_cat(t, pv_preset_name(e, p));
        }
        app_say(snd_edited_now() ? "YOUR SOUND (EDITED)" : "YOUR SOUND", t);
    } else if (row <= PV_K_COUNT) {
        int_text((int32_t)snd_knob(row - 1u), t);
        text_cat(t, " OF 127");
        app_say(snd_knob_name(row - 1u), t);
    } else if (snd_armed && (int32_t)(ui.now - snd_armed) < 0) app_say("REVERT?", "PRESS EDIT: AS IT WAS MADE");
    else app_say("REVERT", snd_edited_now() ? "TURN SELECT, THEN EDIT" : "IT'S AS IT WAS MADE");
}
static void sound_audition(void)         /* your keys play the sound you're editing */
{
    if (snd_slot == MIX_SLOT) { post(EV_PLAYER, rec.inst, 0); return; }   /* the mix: your own instrument */
    post(EV_PLAYER, PV_SRC_SPECIES(snd_slot / PV_PRESETS, snd_slot % PV_PRESETS), 0);
}
static void sound_change(int32_t d)
{
    uint32_t e = snd_slot / PV_PRESETS, p = snd_slot % PV_PRESETS, row = ui.cursor, k;
    if (row == 0u) {
        snd_slot = (uint8_t)((snd_slot + SND_SLOTS + (d > 0 ? 1u : SND_SLOTS - 1u)) % SND_SLOTS);
        sound_audition();
    } else if (row <= PV_K_COUNT && snd_slot == MIX_SLOT) {
        int32_t v;
        if (rec.mix_edited != 1u) {
            for (k = 0; k < PV_M_COUNT; k++) rec.mixk[k] = (uint8_t)pv_mix_knob(k);
            rec.mix_edited = 1;
        }
        v = clamp((int32_t)rec.mixk[row - 1u] + d * ((ui.btn >> B_SEL & 1u) ? 1 : 4), 0, 127);
        rec.mixk[row - 1u] = (uint8_t)v;
        pv_mix_set(row - 1u, (uint32_t)v);
        rec_dirty = 1;
    } else if (row <= PV_K_COUNT) {
        int32_t v;
        if (!(rec.snd_edited >> snd_slot & 1u)) {   /* the first change: start from the preset as made */
            for (k = 0; k < PV_K_COUNT; k++) rec.snd[snd_slot][k] = (uint8_t)pv_preset_knob(e, p, k);
            rec.snd_edited = (uint16_t)(rec.snd_edited | 1u << snd_slot);
        }
        v = clamp((int32_t)rec.snd[snd_slot][row - 1u] + d * ((ui.btn >> B_SEL & 1u) ? 1 : 4), 0, 127);
        rec.snd[snd_slot][row - 1u] = (uint8_t)v;
        pv_preset_set(e, p, row - 1u, (uint32_t)v);
        rec_dirty = 1;
    } else {                             /* Revert: armed for 5 s; EDIT reverts */
        snd_armed = d > 0 && snd_edited_now() ? ui.now + 5000u : 0u;
        if (d > 0 && !snd_armed && snd_edited_now()) snd_armed = 1u;
    }
    sound_say();
}
static void sound_open(void)
{
    ui.back_mode = ui.mode == MODE_HATCH ? MODE_HATCH : MODE_HOME;
    ui.mode = MODE_SOUND;
    ui.cursor = 0;
    snd_armed = 0;
    snd_slot = (uint8_t)(ui.back_mode == MODE_HATCH ? ui.egg * PV_PRESETS + ui.egg_preset : pet.engine * PV_PRESETS + pet.preset);
    sound_audition();
    seq_update();
    sound_say();
}
static void settings_open(void)
{
    ui.back_mode = ui.mode == MODE_HATCH ? MODE_HATCH : MODE_HOME;
    ui.mode = MODE_SETTINGS;
    ui.cursor = 0;
    seq_update();
    setting_say();
}

static uint32_t pet_score(void)          /* the hall of fame's: time together, growing up, friends, games */
{
    return pet.play_seconds / 60u + 40u * pet.stage + 10u * popcount(pet.friends_met) + 25u * popcount(pet.souvenirs) +
           5u * pet.best_bounce + 15u * pet.awards_life;
}
static void hof_add(void)                /* a Fresh Start: the pet you had takes its place in the hall */
{
    hof_t e;
    uint32_t i, at;
    if (!pet.hatched) return;
    for (i = 0; i < 8u; i++) e.name[i] = pet.name[i];
    e.species = pet.engine;
    e.persona = pet.persona;
    e.stage = pet.stage;
    e.awards = pet.awards_life;
    e.days = pet.session_day;
    e.score = (uint16_t)(pet_score() > 65535u ? 65535u : pet_score());
    for (at = 0; at < rec.hof_n && rec.hof[at].score >= e.score; at++) {}
    if (at >= HOF_N) return;
    for (i = (rec.hof_n < HOF_N ? rec.hof_n : HOF_N - 1u); i > at; i--) rec.hof[i] = rec.hof[i - 1u];
    rec.hof[at] = e;
    if (rec.hof_n < HOF_N) rec.hof_n++;
}
static void bests_check(void)            /* the pet's days and score against your bests */
{
    uint32_t sc = pet_score();
    if (pet.session_day > rec.best_days) { rec.best_days = pet.session_day; rec_dirty = 1; }
    if (sc > rec.best_score) { rec.best_score = (uint16_t)(sc > 65535u ? 65535u : sc); rec_dirty = 1; }
    if (pet.hatched && pet.session_day >= 7u) award(A_WEEK);
}

void app_init(void)
{
    pv_init(SR);
    pet_load();
    rec_load();
    if (rec_was_old && pet.musician) rec.musician = 1;   /* Musician mode was the pet's; now it's a setting */
    sound_apply_all();
    PET_FAR(pv_player)(rec.inst);
    PET_FAR(pv_echo)(rec.echo);
    PET_FAR(pv_player_tone)(rec.tone);
    if (pet.weather == 2u) PET_FAR(pv_rain)(45u);
    if (!pet.session_day) pet.session_day = 1;   /* the day goes on where it was (the pet clock) */
    new_day();
    ui.rng = 0x9E3779B9u ^ (uint32_t)pet.session_day * 7919u;
    ui.bpm = 92;
    ui.chaos = 64;
    ui.octave = (int8_t)(pet.octave_plus2 - 2);
    ui.mode = pet.hatched ? MODE_HOME : MODE_HATCH;
    ui.last_note = -1;
    PET_FAR(pv_species)(pet.engine, pet.preset);
    pet_seq_init(&seq, ui.rng);
    seq_update();
}

static void sw_shell(int on);
static void bird_answered(void);
static const char *bird_name(void);
static void go_home(void)
{
    if (ui.mode == MODE_BOUNCE) {        /* a game left early: its two notes end, the keys come back */
        ui.octave = ui.oct_before;
        if (ui.phase == 1u) post(EV_PET_OFF, ui.taps[0], 0);
        if (ui.phase == 3u) post(EV_PET_OFF, ui.taps[1], 0);
    }
    if (ui.holding[0]) { post(EV_HOLD_OFF, ui.holding[0], 0); post(EV_HOLD_OFF, ui.holding[1], 0); ui.holding[0] = 0; }
    if (ui.mode == MODE_WALK && ui.walk_bass) { post(EV_HOLD_OFF, ui.walk_bass, 0); ui.walk_bass = 0; ui.lean = 0; }
    if (ui.mode == MODE_SANDWICH && ui.sw_round && !ui.sw_next_at) sw_shell(0);
    if (ui.mode == MODE_CLOCK && ui.clk_drone) { post(EV_HOLD_OFF, ui.clk_drone, 0); ui.clk_drone = 0; }
    ui.mode = MODE_HOME;
    hint(0, 0);
    seq_update();
}

static uint8_t leaning(void)             /* the adult it would grow into today */
{
    uint32_t i, best = 0;
    for (i = 1; i < 7u; i++)
        if (pet.habit[i] > pet.habit[best]) best = i;
    if (pet.sickness >= 75u) return GENRE_BLACK_METAL;          /* high Metal through adulthood: the Overlord */
    return pet.habit[best] ? (uint8_t)(best + 1u) : GENRE_NONE;
}
static void evolve(void)                 /* a teen grows up into what it has heard most */
{
    pet.persona = leaning();
    if (pet.persona == GENRE_NONE) {     /* never played with: a surprise (but not the Overlord) */
        static const uint8_t ANY[6] = {GENRE_JAZZ_CAT, GENRE_CLUB_DJ, GENRE_JUNKYARD_FOLK, GENRE_AMBIENT_SPACE,
                                       GENRE_CHIPTUNE, GENRE_VELVET_CROONER};
        pet.persona = ANY[rnd() % 6u];
    }
    pet.stage = STAGE_ADULT;
    pet.room = PERSONA_ROOM[pet.persona];
    pet.props_mask |= (uint16_t)(1u << pet.persona);
    save_later(1, 0);
    seq_update();
    app_say("EVOLVED!", PERSONA[pet.persona]);
    rec.species_adult |= (uint8_t)(1u << pet.engine);
    rec.personas |= (uint8_t)(1u << pet.persona);
    rec_dirty = 1;
    if (pet.persona == GENRE_BLACK_METAL) award(A_OVERLORD);
    if (popcount(rec.personas) >= 4u) award(A_GENRES);
    if (rec.species_adult == (1u << ENGINE_COUNT) - 1u) award(A_COLLECTOR);
    award(A_ADULT);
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
        if (pet.meals_today < 255u) pet.meals_today++;
        if (pet.meals_today > MEALS_A_DAY) {   /* a fourth meal today: stuffed */
            pet.hunger = stat_add(pet.hunger, (score * 35 / 100 + ui.fed_chord) / 3);
            pet.happiness = stat_add(pet.happiness, -2);
        } else {
            pet.hunger = stat_add(pet.hunger, score * 35 / 100 + ui.fed_chord);
            pet.happiness = stat_add(pet.happiness, score / 12 + (rec.musician ? 5 : 0));
        }
        ui.ate_at_h = pet.age_h;
        if (m == PET_MODE_PHRYGIAN || m == PET_MODE_LOCRIAN) { pet.sickness = stat_add(pet.sickness, 4); habit(H_METAL, 2); }
        else if (m == PET_MODE_LYDIAN) pet.sickness = stat_add(pet.sickness, -3);   /* sweet meals soothe */
        else habit(m == PET_MODE_DORIAN ? H_JAZZ : H_FOLK, (uint32_t)score / 25u);
        go_home();
        pet_dirty = 1;
        save_later(1, 0);                      /* a milestone: a craving met */
        int_text(score, t);
        text_cat(t, "% IN TASTE");
        if (score >= 75 && pet.meals_today <= MEALS_A_DAY) song_soon(60);
        react(pet.meals_today > MEALS_A_DAY ? FACE_GRUMPY : score >= 75 ? FACE_DELIGHT : score >= 40 ? FACE_HAPPY : FACE_YUCK, 2600u);
        app_say(pet.meals_today > MEALS_A_DAY ? "STUFFED..." : score >= 75 ? "YUM!" : score >= 40 ? "NOT BAD" : "BLEH...",
                pet.meals_today > MEALS_A_DAY ? "THAT'S A LOT FOR ONE DAY" : t);
        rec.meals++;
        rec.dishes |= (uint8_t)(1u << ui.food);
        if (score > rec.best_meal) rec.best_meal = (uint8_t)score;
        rec_dirty = 1;
        award(A_MEAL);
        if (score >= 100) award(A_GOURMET);
        if (rec.dishes == 0x0Fu) award(A_CHEF);
        if (rec.musician && score >= 75) award(A_BY_HEART);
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
        rec.diners++;
        rec_dirty = 1;
        if (rec.diners >= 5u) award(A_REGULAR);
        if (score >= 60 && !(pet.souvenirs >> f & 1u)) {   /* a Hybrid Preset for the Scrapbook */
            pet.souvenirs |= (uint16_t)(1u << f);
            text_set(t, SPECIES[pet.engine]);
            text_cat(t, " X ");
            text_cat(t, SPECIES[f]);
            go_home();
            save_later(1, 0);
            app_say("SOUVENIR PATCH!", t);
            award(A_SOUVENIR);
            return;
        }
        go_home();
        pet_dirty = 1;
        save_later(1, 0);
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
    rec.gremlins++;
    rec_dirty = 1;
    if (how[0] == 'M') award(A_EAR_POP);     /* "MATCHED BY EAR" */
    if (rec.gremlins >= 10u) award(A_GHOST);
}

/* ------------------------------------------------------------------ Contour Bounce --- */
#define BOUNCE_ROUNDS 6u
static void bounce_round(void)           /* it sings two notes: the interval shrinks as you get them right */
{
    int32_t a = 36 + (int32_t)(rnd() % 50u), b, lo, hi, o, best = 0, bd = 999;   /* anywhere from C2 to C#6 */
    ui.answer_up = (uint8_t)(rnd() & 1u);
    b = a + (ui.answer_up ? 1 : -1) * (int32_t)ui.interval;
    lo = a < b ? a : b;
    hi = a < b ? b : a;
    for (o = -2; o <= 2; o++) {          /* the keys jump to the octave the two notes sit in (the nearest that holds both) */
        int32_t bed = PET_KEY_LOWEST_NOTE + 12 * o, d = (lo + hi) / 2 - (bed + 13);
        if (lo >= bed && hi <= bed + NKEYS - 1 && (d < 0 ? -d : d) < bd) { bd = d < 0 ? -d : d; best = o; }
    }
    if (bd == 999) { a = 60 + (int32_t)(rnd() % 7u); b = a + (ui.answer_up ? 1 : -1) * (int32_t)ui.interval; best = 0; }
    {                                    /* the hint says where the keys are now */
        char t[28] = "UP OR DOWN? KEYS AT OCT ";
        ui.octave = (int8_t)best;
        text_cat(t, best > 1 ? "+2" : best > 0 ? "+1" : best == 0 ? "0" : best < -1 ? "-2" : "-1");
        hint(t, "PLAY THE TWO: SILVER OR GOLD");
    }
    ui.first_key = a;
    ui.taps[0] = (uint32_t)a;            /* (the two notes, for the cue) */
    ui.taps[1] = (uint32_t)b;
    ui.phase = 0;
    ui.phase_at = ui.now;
    ui.answered = 0;
    ui.first_key_set = 0;
    ui.result = 0;
}
static void start_bounce(void)
{
    uint32_t i;
    ui.mode = MODE_BOUNCE;
    ui.round = 0;
    ui.score = ui.silver = ui.gold = 0;
    for (i = 0; i < 8u; i++) ui.bstar[i] = 0;
    ui.interval = 7;
    ui.oct_before = ui.octave;
    hint("UP OR DOWN? PLAY THE TWO NOTES", "FOR A SILVER OR GOLD STAR");
    seq_update();
    app_say("CONTOUR BOUNCE", "LISTEN: UP OR DOWN?");
    bounce_round();
    ui.phase_at = ui.now + 600u;         /* a breath first */
}
static void bounce_answer(int up, int32_t k1, int32_t k2)   /* k1, k2: the two keys' notes (-1: a knob) */
{
    if (ui.phase < 4u || ui.answered) return;
    ui.answered = 1;
    if ((up != 0) == (ui.answer_up != 0)) {
        int32_t iv = k2 - k1;
        ui.score++;
        ui.result = 1;
        ui.bstar[ui.round % 8u] = 2;
        if (k1 >= 0 && k1 == (int32_t)ui.taps[0] && k2 == (int32_t)ui.taps[1]) {   /* gold: the very notes */
            ui.bstar[ui.round % 8u] = 4;
            ui.gold++;
            ui.result = 3;
            post(EV_DRUM, 51u, 90u);
        } else if (k1 >= 0 && (iv < 0 ? -iv : iv) == (int32_t)ui.interval) {   /* silver: the interval, anywhere */
            ui.bstar[ui.round % 8u] = 3;
            ui.silver++;
            ui.result = 2;
            post(EV_DRUM, 42u, 90u);
        }
        if (ui.interval > 1u) ui.interval--;   /* stealth: the next interval is smaller */
        post(EV_DRUM, 37u, 80u);
    } else {
        ui.result = -1;
        ui.bstar[ui.round % 8u] = 1;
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
    case 4: if (t >= 6000u) bounce_answer(!ui.answer_up, -1, -1); break;   /* too slow: a miss */
    case 5:
        if (t >= 900u) {
            if (++ui.round >= BOUNCE_ROUNDS) {
                char s[28] = "", n[6];
                int_text(ui.score, s);
                text_cat(s, " OF 6");
                if (ui.silver) { int_text(ui.silver, n); text_cat(s, ", "); text_cat(s, n); text_cat(s, " SILVER"); }
                if (ui.gold) { int_text(ui.gold, n); text_cat(s, ", "); text_cat(s, n); text_cat(s, " GOLD"); }
                ui.octave = ui.oct_before;   /* the keys come back to where you had them */
                pet.happiness = stat_add(pet.happiness, (pet.games_hour & 1u) ? ui.score : ui.score * 2);   /* again, this hour: less */
                pet.happiness = stat_add(pet.happiness, ui.silver * 2 + ui.gold * 4);
                pet.games_hour |= 1u;
                if (ui.score > pet.best_bounce) pet.best_bounce = ui.score;
                pet_dirty = 1;
                go_home();
                app_say(ui.score >= 5 ? "GREAT EARS!" : ui.score >= 3 ? "NICE BOUNCING" : "KEEP LISTENING", s);
                rec.bounces++;
                if (ui.score > rec.best_bounce) rec.best_bounce = ui.score;
                rec_dirty = 1;
                if (ui.gold > rec.best_gold) rec.best_gold = ui.gold;
                if (ui.score >= 5u) award(A_EARS);
                if (ui.score >= BOUNCE_ROUNDS) award(A_PITCH);
                if (ui.silver || ui.gold) award(A_SILVER);
                if (ui.gold) award(A_GOLD);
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
        pet.happiness = stat_add(pet.happiness, (pet.games_hour & 2u) ? ui.hits / 2u : ui.hits);   /* again, this hour: less */
        pet.hunger = stat_add(pet.hunger, (pet.games_hour & 2u) ? -3 : 0);                        /* and tired */
        pet.games_hour |= 2u;
        habit(H_DJ, ui.hits / 3u);
        pet_dirty = 1;
        go_home();
        app_say(ui.hits >= 10 ? "SPEEDY!" : ui.hits >= 6 ? "GOOD HOPS" : "OOF, TRY AGAIN", s);
        rec.hurdles++;
        if (ui.hits > rec.best_hurdles) rec.best_hurdles = ui.hits;
        rec_dirty = 1;
        if (ui.hits >= 10u) award(A_HOPPER);
        if (ui.hits >= HURDLES) award(A_SWEEP);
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
        award(A_GROUNDED);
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
    save_later(1, 0);
    app_say("ZZZ...", why);
}
static void wake(void)
{
    if (ui.mode != MODE_SLEEP) return;
    ui.mode = MODE_HOME;
    seq_update();
    app_say("GOOD MORNING!", "");
    song_soon(80);
}

static uint32_t hour_now(void) { return pet.clock_min / 60u; }
static int night(void) { uint32_t h = hour_now(); return h >= 22u || h < 6u; }

static void events_hour(void);
static void hour_tick(void)              /* every pet-hour: its needs move, it grows, things may happen */
{
    int asleep = ui.mode == MODE_SLEEP;
    pet.age_h++;
    pet.games_hour = 0;
    pet.hunger = stat_add(pet.hunger, asleep ? -1 : -3);
    pet.cleanliness = stat_add(pet.cleanliness, asleep ? 0 : -3);
    if (asleep) pet.happiness = stat_add(pet.happiness, night() ? 3 : 1);   /* a night's sleep, or a nap */
    else if (night()) pet.happiness = stat_add(pet.happiness, -1);          /* up past its bedtime: sleepy */
    if (pet.hunger < 30u || pet.cleanliness < 30u) pet.happiness = stat_add(pet.happiness, -2);
    if (pet.hunger < 20u || pet.cleanliness < 25u) pet.sickness = stat_add(pet.sickness, 2);
    else if (pet.hunger > 60u && pet.cleanliness > 60u) pet.sickness = stat_add(pet.sickness, -1);
    if (pet.sickness >= 50u) habit(H_METAL, 1);
    if (pet.stage != STAGE_ADULT && ui.mode == MODE_HOME) {   /* its leaning changed: say so, no surprises */
        uint8_t l = leaning();
        if (ui.leaning_was && l != ui.leaning_was && l != GENRE_NONE) {
            char t[28] = "NOW LEANING ";
            text_cat(t, PERSONA[l]);
            app_say("CHANGING ITS TUNE", t);
        }
        ui.leaning_was = l;
    }
    if (pet.stage == STAGE_BABY && pet.age_h >= TEEN_AT_H) {
        pet.stage = STAGE_TEEN;
        save_later(1, 0);
        app_say("GROWING UP!", "NOW A TEEN");
        award(A_TEEN);
    } else if (pet.stage == STAGE_TEEN && pet.age_h >= ADULT_AT_H && ui.mode == MODE_HOME) {
        evolve();
    }
    if (ui.mode == MODE_HOME && (ui.chaos >= 230u || (pet.happiness < 35u && (rnd() & 3u) == 0u)))
        start_tantrum();                 /* 100 % chaos, or a grumpy pet: the loop runs away */
    if (asleep && night() == 0 && hour_now() == WAKE_HOUR) wake();          /* morning */
    gremlin_check();
    events_hour();
    seq_update();
    pet_dirty = 1;
    ui.redraw = 1;
    bests_check();
    if (rec_dirty && (pet.age_h & 3u) == 0u) save_later(0, 1);   /* the counters: every 4 pet-hours */
}

static void day_tick(void)               /* midnight: a new day, a new Key & Mode */
{
    pet.session_day++;
    pet.meals_today = 0;
    new_day();
    save_later(1, 0);
    bests_check();
    if (ui.mode != MODE_SLEEP) app_say("MIDNIGHT", "A NEW DAY, A NEW KEY");
}

static void clock_step(uint32_t ms)      /* the pet clock: a minute each PET_MIN_MS awake, four asleep at night */
{
    static uint32_t acc, sec;
    if (ui.mode == MODE_HATCH) return;
    acc += ms * (ui.mode == MODE_SLEEP && night() ? 4u : 1u);
    if ((sec += ms) >= 1000u) { sec -= 1000u; pet.play_seconds++; }
    while (acc >= PET_MIN_MS) {
        acc -= PET_MIN_MS;
        if (++pet.clock_min >= 1440u) { pet.clock_min = 0; day_tick(); }
        if (pet.clock_min % 60u == 0u) hour_tick();
    }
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
    rec.pets++;
    rec.rooms |= 1u;
    app_say("IT HATCHED!", SPECIES_LINE[pet.engine]);
    award(A_HATCH);
    rec_save();
}

/* ------------------------------------------------------------------ talk --- */
/* Between songs they talk: little phrases of nonsense syllables from a formant voice (pet_voice pv_talk), each
 * species its own pitch and vowels. A friend over: side conversations, turn by turn. Alone: muttering, and a word
 * for whatever happens (a bird: "ooh?"). While you play, they hush and listen. */
static void say(uint32_t who, uint32_t syl, uint32_t contour)
{
    uint32_t sp = who ? (ui.visitor ? ui.visitor - 1u : pet.engine) : pet.engine;
    int32_t v = who ? rec.friend_voice[sp & 3u] : pet.voice;
    if (ui.mode == MODE_SLEEP || ui.mode == MODE_HATCH) return;
    post(EV_TALK, (who & 1u) | sp << 1, syl | contour << 4 | (uint32_t)(v + 8) << 6);
    ui.said[who & 1u] = (uint8_t)contour;
    ui.chats++;
    ui.said_until[who & 1u] = ui.now + 250u * syl + 400u;
}
static void chat_step(void)
{
    int quiet = ui.now - ui.last_on_at < 4000u || seq.st_singing || ui.mode != MODE_HOME;
    if (quiet) { ui.chat_turns = 0; return; }
    if (ui.chat_turns) {                 /* a conversation: the next turn once the last one has finished */
        if (pv_talking(0) || pv_talking(1) || (int32_t)(ui.now - ui.chat_at) < 0) return;
        ui.chat_who ^= 1u;
        ui.chat_turns--;
        say(ui.chat_who, 2u + rnd() % 4u, ui.chat_turns == 0u ? PV_SAY_STATEMENT : rnd() % 3u);
        ui.chat_at = ui.now + 350u + rnd() % 500u;
        return;
    }
    if (ui.visitor && (int32_t)(ui.now - ui.chat_at) >= 0) {   /* a friend's over: a side conversation */
        ui.chat_turns = (uint8_t)(1u + rnd() % 4u);
        ui.chat_who = (uint8_t)(rnd() & 1u);
        say(ui.chat_who, 2u + rnd() % 4u, rnd() % 2u ? PV_SAY_QUESTION : PV_SAY_STATEMENT);
        ui.chat_at = ui.now + 8000u + rnd() % 12000u;           /* (the next conversation: in 8 to 20 s) */
        return;
    }
    if (!ui.visitor && (int32_t)(ui.now - ui.mutter_at) >= 0) {   /* alone: a mutter now and then */
        ui.mutter_at = ui.now + 25000u + rnd() % 50000u;
        say(0, 1u + rnd() % 3u, pet.hunger < 30u || pet.happiness < 35u ? PV_SAY_GRUMBLE : PV_SAY_STATEMENT);
    }
}

/* ------------------------------------------------------------------ things that happen --- */
/* Spontaneity: now and then, by the pet clock's time of day, something happens on its own. A friend drops by, rain
 * on the roof, a bird (or at night an owl) calls from outside and waits for you to echo it, a deer passes, a
 * postcard asks for a tune, the lights flicker, hiccups after a meal. Between them, it wanders and looks around.
 * SEL + PLAY (a prototype control) makes the next one happen now. */
enum { EV_NONE, EVT_FRIEND, EVT_RAIN, EVT_BIRD, EVT_OWL, EVT_DEER, EVT_POSTCARD, EVT_FLICKER, EVT_HICCUPS, EVT_COUNT };
static const char *const EVENT_NAME[EVT_COUNT] = {"", "A FRIEND DROPS BY", "RAIN", "A BIRD", "AN OWL", "A DEER",
                                                  "A POSTCARD", "THE LIGHTS FLICKER", "HICCUPS"};
static int has_view(void) { return pet.room == 0u || pet.room == 1u || pet.room == 2u || pet.room == 4u || pet.room == 5u; }

static void pivot_start(void);
static void friend_door(uint32_t next)   /* a friend at the door (next: species + 1), or none (0): goodbye */
{
    ui.visitor = (uint8_t)next;
    ui.door = 1.0f;
    react(next ? FACE_SURPRISE : FACE_SAD, next ? 900u : 1800u);   /* a friend! / goodbye */
    post(EV_VISITOR, next ? next - 1u : ENGINE_COUNT, 0);
    if (ui.key_moved || ui.pivot) {      /* the friend in the other key has gone: back to our own key */
        int moved = ui.key_moved;
        ui.pivot = 0; ui.key_moved = 0;
        hint(0, 0);
        if (moved) seq_update();
    }
    if (!next) return;
    {   /* now and then (or always, with SEL + ARP) a friend arrives humming in a neighbouring key */
        if (next != ENGINE_THUMP_DRUM + 1u && pet.stage != STAGE_BABY && (ui.pivot_force || rnd() % 100u < 35u))
            pivot_start();
        ui.pivot_force = 0;
    }
    pet.friends_met |= (uint8_t)(1u << (next - 1u));
    pet_dirty = 1;
    if ((pet.friends_met | 1u << pet.engine) == (1u << ENGINE_COUNT) - 1u) award(A_NEIGHBOUR);
    if (next == ENGINE_THUMP_DRUM + 1u) { post(EV_DRUM, 38u, 110u); post(EV_DRUM, 37u, 90u); }   /* a fill */
    else { post(EV_HOLD_ON, 76u, 70u); post(EV_HOLD_ON, 83u, 60u); post(EV_HOLD_OFF, 76u, 0); post(EV_HOLD_OFF, 83u, 0); }
}

static uint32_t event_weight(uint32_t e)   /* how likely each is, now: the time of day, the room, what's going on */
{
    uint32_t h = hour_now();
    int day = h >= 6u && h < 21u;
    switch (e) {
    case EVT_FRIEND: return ui.visitor ? 0u : (h >= 10u && h < 21u) ? 4u : day ? 1u : 0u;
    case EVT_RAIN: return 2u;
    case EVT_BIRD: return !has_view() ? 0u : (h >= 5u && h < 11u) ? 5u : day ? 1u : 0u;
    case EVT_OWL: return has_view() && night() ? 4u : 0u;
    case EVT_DEER: return !has_view() ? 0u : ((h >= 5u && h < 8u) || (h >= 17u && h < 20u)) ? 4u : 0u;
    case EVT_POSTCARD: return (h >= 9u && h < 17u) ? 3u : 0u;
    case EVT_FLICKER: return (h >= 19u || h < 3u) ? 2u : 0u;
    case EVT_HICCUPS: return (uint16_t)(pet.age_h - ui.ate_at_h) <= 1u ? 4u : 1u;
    default: return 0u;
    }
}

static void event_end(const char *a, const char *b)
{
    if (ui.ev == EVT_BIRD || ui.ev == EVT_OWL) post(EV_LANE_OFF, PV_LANE_BIRD, 0);   /* its call ends with it */
    if (ui.ev_at && (int32_t)(ui.ev_at - (ui.now + PET_HOUR_MS)) < 0) ui.ev_at = ui.now + PET_HOUR_MS;   /* a breather */
    if (ui.ev == EVT_RAIN) post(EV_RAIN, pet.weather == 2u ? 45u : 0u, 0);
    ui.ev = EV_NONE;
    ui.flicker = 0;
    hint(0, 0);
    if (a) app_say(a, b);
}

static void call_sing(void)              /* the bird's (or owl's) call: three notes (an owl's two), then it waits */
{
    ui.call_i = 0;
    ui.call_phase = 0;
    ui.call_t = ui.now;
}

static void event_start(uint32_t e)
{
    char t[28] = "";
    if (e == EVT_BIRD || e == EVT_OWL || e == EVT_DEER || e == EVT_POSTCARD) say(0, 2, PV_SAY_QUESTION);   /* "ooh?" */
    if (e == EVT_FLICKER) say(0, 1, PV_SAY_EXCITED);
    ui.ev = (uint8_t)e;
    ui.ev_t0 = ui.now;
    ui.ev_x = 0;
    switch (e) {
    case EVT_FRIEND: {
        uint32_t f;
        do f = rnd() % ENGINE_COUNT; while (f == pet.engine);
        ui.auto_visit = 1;
        ui.visit_until = ui.now + (3u + rnd() % 3u) * PET_HOUR_MS;   /* it stays 3 to 5 pet-hours */
        friend_door(f + 1u);
        song_soon(50);                   /* (sometimes they sing together, after hello) */
        ui.chat_turns = 2;               /* hello! hello! */
        ui.chat_who = 1;
        say(0, 2, PV_SAY_EXCITED);
        ui.chat_at = ui.now + 900u;
        text_set(t, SPECIES[f]);
        text_cat(t, " DROPPED BY");
        app_say("KNOCK KNOCK!", t);
        hint("ENV: THE DINER", "ARP: SAY GOODBYE");
        ui.ev = EV_NONE;                 /* (the visit goes on by itself) */
        ui.ev_until = ui.now + 6000u;
        break;
    }
    case EVT_RAIN:
        ui.ev_until = ui.now + (1u + rnd() % 3u) * PET_HOUR_MS;
        post(EV_RAIN, 70u, 0);
        habit(H_AMBIENT, 2);
        song_soon(40);
        app_say("RAIN", "ON THE ROOF");
        break;
    case EVT_BIRD: case EVT_OWL: {
        uint32_t i, n = e == EVT_OWL ? 2u : 3u;
        uint16_t mask = pet_music_pc_mask(ui.day_root, (PetMode)ui.day_mode);
        for (i = 0; i < n; i++) {        /* its call, in today's key: high for a bird, low for an owl */
            uint32_t note = (e == EVT_OWL ? 55u : 76u) + rnd() % 8u;
            while (!(mask >> (note % 12u) & 1u)) note++;
            ui.call[i] = (uint8_t)note;
        }
        ui.call_n = (uint8_t)n;
        ui.ev_until = ui.now + 20000u;
        call_sing();
        hint(e == EVT_OWL ? "AN OWL CALLS: ECHO IT" : "A BIRD SINGS: ECHO IT", "ANY OCTAVE");
        break;
    }
    case EVT_DEER:
        ui.ev_until = ui.now + 9000u;
        app_say("SHH...", "A DEER, OUTSIDE");
        break;
    case EVT_POSTCARD: {
        uint32_t f;
        do f = rnd() % ENGINE_COUNT; while (f == pet.engine);
        ui.req_mode = (uint8_t)(rnd() % PET_MODE_COUNT);
        ui.req_n = ui.req_good = 0;
        ui.ev_x = (int32_t)f;
        ui.ev_until = ui.now + 2u * PET_HOUR_MS;
        text_set(t, "A POSTCARD FROM ");
        text_cat(t, SPECIES[f]);
        app_say(t, "");
        text_set(t, "8 NOTES IN ");         /* with its root: the lit keys show the way */
        text_cat(t, NOTE_NAME[ui.day_root]);
        text_cat(t, " ");
        text_cat(t, MODE_NAME[ui.req_mode]);
        hint("A SONG REQUEST:", t);
        break;
    }
    case EVT_FLICKER:
        ui.ev_until = ui.now + 2500u;
        ui.flicker = 1;
        ui.stretch = 0.3f;
        post(EV_DRUM, 39u, 50u);
        app_say("BZZT!", "THE LIGHTS FLICKER");
        if (pet.cleanliness > 40u) pet.cleanliness = stat_add(pet.cleanliness, -12);   /* a gremlin may slip in */
        break;
    case EVT_HICCUPS:
        ui.hic = 0;
        ui.ev_until = ui.now + 20000u;
        hint("HIC! IT HAS THE HICCUPS", "HOLD A LOW NOTE TO CALM IT");
        break;
    default: ui.ev = EV_NONE; break;
    }
}

static void events_hour(void)            /* each pet-hour: maybe something happens within it */
{
    if (!ui.ev_at && (rnd() % 100u) < 45u) ui.ev_at = ui.now + rnd() % PET_HOUR_MS;
}

static void event_pick(void)
{
    uint32_t e, total = 0, r;
    for (e = 1; e < EVT_COUNT; e++) total += event_weight(e);
    if (!total) return;
    r = rnd() % total;
    for (e = 1; e < EVT_COUNT; e++) {
        uint32_t w = event_weight(e);
        if (r < w) { event_start(e); return; }
        r -= w;
    }
}

static void idle_step(void)              /* between events: it wanders, looks out, stretches, yawns */
{
    uint32_t r;
    if (ui.now - ui.last_on_at < 5000u || seq.st_singing || (int32_t)(ui.now - ui.idle_at) < 0) return;
    ui.idle_at = ui.now + 6000u + rnd() % 9000u;
    r = rnd() % 10u;
    if (r < 4u && !ui.visitor) ui.wander_to = (float)((int32_t)(rnd() % 73u) - 36);
    else if (r < 6u && has_view()) { ui.look_x = -0.9f; ui.look_y = -0.6f; }      /* out the window */
    else if (r < 7u) { ui.look_x = 0.9f; ui.look_y = -0.2f; }                       /* the door */
    else if (r < 8u) ui.stretch = 0.3f;
    else if (r < 9u && night()) { ui.stretch = 0.15f; app_say("*YAWN*", "IT'S PAST ITS BEDTIME"); }
    else ui.wander_to = 0.0f;
}

static void events_step(void)            /* every frame */
{
    ui.wander += (ui.wander_to - ui.wander) * 0.03f;
    if (ui.mode == MODE_HATCH) return;
    if (ui.auto_visit && ui.visitor && ui.mode == MODE_HOME && (int32_t)(ui.now - ui.visit_until) >= 0) {
        char t[28] = "";
        text_set(t, SPECIES[ui.visitor - 1u]);
        text_cat(t, " HEADED HOME");
        ui.auto_visit = 0;
        say(1, 2, PV_SAY_STATEMENT);     /* bye now */
        friend_door(0);
        ui.farewells++;
        app_say("SEE YOU!", t);
    }
    if (!ui.ev && ui.ev_until && (int32_t)(ui.now - ui.ev_until) >= 0) { ui.ev_until = 0; hint(0, 0); }   /* the knock's hint */
    if (ui.mode != MODE_HOME) {          /* away from home mid-call: the bird stops, and sings it again later */
        if ((ui.ev == EVT_BIRD || ui.ev == EVT_OWL) && (ui.call_phase & 1u)) {
            post(EV_LANE_OFF, PV_LANE_BIRD, 0);
            ui.call_phase = 0;
        }
        return;
    }
    idle_step();
    chat_step();
    if (ui.song_at && (int32_t)(ui.now - ui.song_at) >= 0) {   /* it breaks into song */
        ui.song_at = 0;
        if (!seq.st_singing && ui.now - ui.last_on_at > 3000u) { pet_seq_inspire_now(&seq); ui.songs++; }
    }
    if (!ui.ev && ui.ev_at && (int32_t)(ui.now - ui.ev_at) >= 0) { ui.ev_at = 0; event_pick(); }
    switch (ui.ev) {
    case EVT_BIRD: case EVT_OWL:
        if (ui.call_phase < ui.call_n * 2u) {   /* the call: each note 260 ms (an owl's 520), a breath between */
            uint32_t len = ui.ev == EVT_OWL ? 520u : 260u, idx = ui.call_phase / 2u;
            if (!(ui.call_phase & 1u) && ui.now - ui.call_t >= 140u) {
                post(EV_BIRD_ON, ui.call[idx], 90u);
                ui.call_phase++;
                ui.call_t = ui.now;
            } else if ((ui.call_phase & 1u) && ui.now - ui.call_t >= len) {
                post(EV_BIRD_OFF, ui.call[idx], 0);
                ui.call_phase++;
                ui.call_t = ui.now;
            }
        }
        if (ui.bird_called && ui.call_phase >= ui.call_n * 2u) {   /* a bird you called: it answered */
            char t[24] = "";
            text_set(t, bird_name());
            text_cat(t, "!");
            bird_answered();
            event_end(t, "IT ANSWERED YOUR CALL");
            break;
        }
        if ((int32_t)(ui.now - ui.ev_until) >= 0) event_end(ui.ev == EVT_OWL ? "WHOO..." : "IT FLEW OFF", "MAYBE NEXT TIME");
        break;
    case EVT_HICCUPS:
        if (ui.now - ui.ev_t0 > (uint32_t)ui.hic * 1700u + 800u) {   /* hic! a hop and a click */
            ui.hic++;
            ui.squash = 0.6f;
            post(EV_DRUM, 37u, 70u);
        }
        if ((int32_t)(ui.now - ui.ev_until) >= 0) event_end("...HIC", "THEY WENT AWAY ON THEIR OWN");
        break;
    case EVT_RAIN:
        if ((int32_t)(ui.now - ui.ev_until) >= 0) event_end("THE RAIN STOPPED", "");
        break;
    case EVT_DEER: case EVT_FLICKER:
        ui.look_x = ui.ev == EVT_DEER ? -0.9f : ui.look_x;
        ui.look_y = ui.ev == EVT_DEER ? -0.5f : ui.look_y;
        if ((int32_t)(ui.now - ui.ev_until) >= 0) event_end(0, 0);
        break;
    case EVT_POSTCARD:
        if ((int32_t)(ui.now - ui.ev_until) >= 0) event_end("THE POSTCARD", "BLEW AWAY");
        break;
    default: break;
    }
}

static void events_key(uint32_t note, uint32_t held_ms, int down)   /* your keys, during an event */
{
    if (ui.mode != MODE_HOME) return;
    if (down && (ui.ev == EVT_BIRD || ui.ev == EVT_OWL) && ui.call_phase >= ui.call_n * 2u) {
        if (note % 12u == ui.call[ui.call_i] % 12u) {
            if (++ui.call_i >= ui.call_n) {
                pet.happiness = stat_add(pet.happiness, 10);
                pet_dirty = 1;
                event_end(ui.ev == EVT_OWL ? "WHOO-WHOO!" : "TWEET!", "YOU ECHOED ITS CALL");
                song_soon(70);
                award(A_BIRDSONG);
            }
        } else {
            ui.call_i = 0;               /* not quite: it sings it again */
            ui.call_phase = 0;
            ui.call_t = ui.now + 600u;
        }
    } else if (down && ui.ev == EVT_POSTCARD) {
        ui.req_n++;
        if (pet_music_note_in_mode((uint8_t)note, ui.day_root, (PetMode)ui.req_mode)) ui.req_good++;
        if (ui.req_n >= 8u) {
            int good = ui.req_good >= 6u;
            pet.happiness = stat_add(pet.happiness, good ? 8 : 2);
            pet_dirty = 1;
            event_end(good ? "SENT!" : "SENT, SORT OF", good ? "THEY'LL LOVE IT" : "A BIT OUT OF MODE");
            if (good) award(A_PEN_PAL);
        }
    } else if (!down && ui.ev == EVT_HICCUPS && note < 60u && held_ms >= 800u) {
        pet.happiness = stat_add(pet.happiness, 5);
        event_end("PHEW", "THE HICCUPS ARE GONE");
    }
}

/* ------------------------------------------------------------------ the duet: harmony --- */
enum { HARM_AUTO, HARM_THIRD, HARM_FIFTH, HARM_SIXTH, HARM_OCTAVE, HARM_COUNT };
static const char *const HARM_NAME[HARM_COUNT] = {"ITS CHOICE", "A THIRD ABOVE", "A FIFTH ABOVE", "A SIXTH ABOVE",
                                                  "AN OCTAVE ABOVE"};
static uint32_t harmony_kind(void)       /* AUTO: what its persona likes */
{
    uint32_t g = pet.stage == STAGE_ADULT ? pet.persona : GENRE_NONE;
    if (rec.harmony && rec.harmony < HARM_COUNT) return rec.harmony;
    switch (g) {
    case GENRE_BLACK_METAL: case GENRE_CHIPTUNE: return HARM_FIFTH;   /* power chords; open chip fifths */
    case GENRE_JAZZ_CAT: return HARM_SIXTH;
    case GENRE_CLUB_DJ: return HARM_OCTAVE;
    default: return HARM_THIRD;
    }
}
static uint8_t harmony_note(uint32_t note)   /* in the scale it's singing: a diatonic third, fifth, sixth, octave */
{
    static const uint8_t STEPS[HARM_COUNT] = {2, 2, 4, 5, 7};
    uint32_t h = PET_FAR(scale_up)((uint8_t)note, STEPS[harmony_kind()]);
    if (h > 96u) h -= 12u;
    return (uint8_t)h;
}

/* ------------------------------------------------------------------ input --- */
static int32_t key_note(uint32_t k) { return clamp(PET_KEY_LOWEST_NOTE + (int32_t)k + 12 * ui.octave, 0, 127); }

static void habit_key(uint32_t h, uint32_t pts)   /* a habit from the keys: each style at most once a second, */
{                                                  /* so it grows into what you do most, not what makes most notes */
    if (ui.habit_key_at[h] && ui.now - ui.habit_key_at[h] < 1000u) return;
    ui.habit_key_at[h] = ui.now ? ui.now : 1u;
    habit(h, pts);
}
static void habits_on_key(int32_t note, uint32_t held_now)
{
    int32_t iv = ui.last_note >= 0 ? note - ui.last_note : 0;
    uint32_t n = 0, k;
    for (k = 0; k < NKEYS; k++) n += held_now >> k & 1u;
    if (n >= 3u) habit_key(H_JAZZ, (ui.day_mode == PET_MODE_DORIAN || ui.day_mode == PET_MODE_MIXOLYDIAN) ? 2u : 1u);
    if (ui.last_on_at && ui.now - ui.last_on_at < 130u) habit_key(H_CHIP, 1);     /* fast runs: arps */
    if ((iv == 7 || iv == -7 || iv == 5 || iv == -5) && ui.day_mode != PET_MODE_PHRYGIAN && ui.day_mode != PET_MODE_LOCRIAN)
        habit_key(H_FOLK, 1);                                                       /* open fifths and fourths */
    if (pet.sickness >= 50u && pet_music_note_in_mode((uint8_t)note, ui.day_root, PET_MODE_PHRYGIAN)) habit_key(H_METAL, 1);
}

/* ------------------------------------------------------------------ harmony --- */
/* The chord you hold (a badge names it), the song's chord (Safe Islands: its notes light bright; Stepping Stones:
 * the rest of the scale, dim; a baby sees only the pentatonic), the Target Star (a teen's 3rd, an adult's 7th,
 * blinking as each chord arrives), and the Cadence Cure (V then I, in the Key of the Day: METAL -10, once an hour). */
#define CHORD_SHOW_MS 1500u
#define STAR_MS 900u
static uint32_t pcs_keys(uint16_t pcs)   /* the keys whose notes are in these pitch classes */
{
    uint32_t m = 0, k;
    for (k = 0; k < NKEYS; k++)
        if (pcs >> ((uint32_t)key_note(k) % 12u) & 1u) m |= 1u << k;
    return m;
}
static uint16_t song_chord_pcs(void)     /* the chord the song is on (0: none, or not a seven-note mode) */
{
    uint8_t mode = seq.st_home_mode;
    if (!seq.st_singing || mode >= PET_MODE_COUNT || pet_scales[mode].count != 7u) return 0;
    return pet_chord_in_mode(seq.st_root_pc, (PetMode)mode, seq.st_chord, pet.stage == STAGE_ADULT ? 4u : 3u);
}
static uint16_t stepping_pcs(void)       /* the song's scale; for a baby, its pentatonic (nothing harsh) */
{
    uint8_t mode = seq.st_home_mode, i;
    uint16_t m = 0;
    if (pet.stage != STAGE_BABY || mode > PET_MODE_LOCRIAN) return pet_music_pc_mask(seq.st_root_pc, (PetMode)mode);
    {
        static const uint8_t MAJ[5] = {0, 1, 2, 4, 5}, MIN[5] = {0, 2, 3, 4, 6};   /* degrees */
        int bright = mode == PET_MODE_IONIAN || mode == PET_MODE_LYDIAN || mode == PET_MODE_MIXOLYDIAN;
        for (i = 0; i < 5u; i++)
            m = (uint16_t)(m | 1u << pet_degree_pc(seq.st_root_pc, (PetMode)mode, bright ? MAJ[i] : MIN[i]));
    }
    return m;
}
static int cure_ready(void) { return pet.sickness > 0u && ui.cure_h != (uint16_t)(pet.age_h + 1u); }
/* its face: how it's doing (the stats), or for a moment what just happened. pet_draw.h draws them */
static uint32_t face_now(void)
{
    if (ui.react_until && (int32_t)(ui.now - ui.react_until) < 0) return ui.react;
    if (pet_metal_stage(pet.sickness) >= 2u) return FACE_GRUMPY;   /* (feeling edgy) */
    if (pet.hunger < 25u) return FACE_HUNGRY;
    if (pet.happiness < 30u) return FACE_SAD;
    if (pet.cleanliness < 25u) return FACE_GRUMPY;
    if (night() && ui.now - last_key_at > 8000u) return FACE_SLEEPY;
    if (ui.keys) return FACE_LISTEN;                               /* you're playing: all ears */
    if (pet.happiness >= 70u && pet.hunger >= 45u) return FACE_HAPPY;
    return FACE_CONTENT;
}

static void chime(void)                  /* a little golden chime */
{
    if (rec.cues) post(EV_BIRD_ON, 96u, 30u + 40u * rec.cues / 3u);
    ui.chime_off_at = ui.now + 220u;
}
static void praise(int big)              /* a sparkle; now and then a bit of joy */
{
    ui.sparkle_at = rec.calm ? 0u : ui.now ? ui.now : 1u;
    ui.sparkle_big = (uint32_t)big;
    if (big) react(FACE_DELIGHT, 1100u);
    if (big && ui.now - ui.praise_at > 8000u) {
        ui.praise_at = ui.now;
        pet.happiness = stat_add(pet.happiness, 1);
        pet_dirty = 1;
    }
}
static void cadence_cure(void)
{
    if (ui.mode != MODE_HOME) return;
    if (!rec.calm) ui.bob = 1.0f;
    if (cure_ready()) {
        pet.sickness = stat_add(pet.sickness, -10);
        pet.happiness = stat_add(pet.happiness, 4);
        ui.cure_h = (uint16_t)(pet.age_h + 1u);
        pet_dirty = 1;
        seq_update();
        praise(1);
        chime();
        app_say("AHH... HOME", "V TO I: THE METAL COOLS");
    } else if (pet.sickness > 0u) app_say("SO MUCH CALMER", "ONE CURE AN HOUR");
    else app_say("HOME!", "V TO I");
}
static void pivot_chord(uint8_t root, uint16_t pcs);
static void new_chord(uint8_t root, uint8_t q, uint16_t pcs)   /* you've just made a chord */
{
    uint8_t dom = (uint8_t)((ui.day_root + 7u) % 12u);
    (void)q;
    pivot_chord(root, pcs);
    if (root == dom) ui.dom_at = ui.now ? ui.now : 1u;
    else if (root == ui.day_root && ui.dom_at && ui.now - ui.dom_at < 4000u) { ui.dom_at = 0; cadence_cure(); }
}
static void harmony_step(void)
{
    uint32_t n = 0, k, bass = 99;
    uint16_t pcs = 0;
    if (seq.st_singing && seq.st_chord_n != ui.chord_n_seen) {   /* the song moved to a new chord */
        ui.chord_n_seen = seq.st_chord_n;
        if (pet.stage >= STAGE_TEEN && song_chord_pcs()) {
            ui.star_at = ui.now ? ui.now : 1u;
            ui.star_hit = 0;
            ui.star_pc = pet_degree_pc(seq.st_root_pc, (PetMode)seq.st_home_mode,
                                       (int16_t)(seq.st_chord + (pet.stage == STAGE_ADULT ? 6 : 2)));
        }
    }
    for (k = 0; k < NKEYS; k++)
        if (ui.keys >> k & 1u) {
            uint32_t note = (uint32_t)key_note(k);
            n++;
            pcs = (uint16_t)(pcs | 1u << (note % 12u));
            if (bass == 99u || note < bass) bass = note;
        }
    if (n >= 2u) {
        uint8_t r, q;
        if (pet_chord_name(pcs, (uint8_t)(bass % 12u), &r, &q)) {
            if (!ui.chord_ok || r != ui.chord_root || q != ui.chord_q || ui.now - ui.chord_at > CHORD_SHOW_MS) {
                ui.chord_root = r; ui.chord_q = q; ui.chord_ok = 1;
                new_chord(r, q, pcs);
            }
            ui.chord_at = ui.now;
        }
    }
    if (ui.chord_ok && ui.now - ui.chord_at > CHORD_SHOW_MS) ui.chord_ok = 0;
    if (ui.chime_off_at && (int32_t)(ui.now - ui.chime_off_at) >= 0) { post(EV_BIRD_OFF, 96u, 0); ui.chime_off_at = 0; }
}
static void harmony_key(int32_t note)    /* a note you play over its song: chord tones sparkle; tension leans in */
{
    uint16_t ch = song_chord_pcs();
    uint32_t pc = (uint32_t)note % 12u;
    if (ui.mode != MODE_HOME || !ch) return;
    if (ui.star_at && ui.now - ui.star_at < STAR_MS && pc == ui.star_pc && !ui.star_hit) {   /* on the change */
        ui.star_hit = 1;
        chime();
        praise(1);
        return;
    }
    if (ch >> pc & 1u) {                 /* a Safe Island */
        int smooth = ui.tense_at && ui.now - ui.tense_at < 900u &&
                     (note - (int32_t)ui.tense_note <= 2 && (int32_t)ui.tense_note - note <= 2);
        ui.tense_at = 0;
        praise(smooth);                  /* from a tension note, a step into the chord: a Smooth Landing */
        if (smooth) award(A_SMOOTH);
    } else {                             /* a tension note: up on its tiptoes, curious */
        ui.tiptoe_until = ui.now + 600u;
        ui.tense_at = ui.now ? ui.now : 1u;
        ui.tense_note = (uint8_t)note;
    }
}

/* ------------------------------------------------------------------ jamming (SEQ) --- */
/* SEQ: off, Duet (a harmony to each note), Trade (call and response: play a phrase and pause; it answers, in the
 * way of what it's growing into) and Bandleader (hold chords; it solos over them). And any time it sings, a short
 * phrase and a pause may get a quick echo back. Traded phrases count toward its adult style. */
static uint32_t beat_ms(void) { return (uint32_t)clamp((int32_t)(60000u / (ui.bpm ? ui.bpm : 92u)), 400, 900); }
static void trade_reset(void)
{
    uint32_t i;
    for (i = ui.ans_i; i < ui.ans_n; i++)   /* anything it's still singing: off */
        if (!ui.ans_on[i]) post(EV_PET_OFF, ui.ans_note[i], 0);
    ui.ans_n = ui.ans_i = 0;
    ui.ph_n = 0;
    ui.ph_chord = 0;
}
static uint32_t ans_poly_max, answers;  /* (tests) the most answer notes it held at once; answers sung */
static uint8_t an_n, an_note[16], an_vel[16];   /* the answer's notes, before they become on/off events */
static int32_t an_at[16], an_end[16];
static void ans_add(int32_t note, int32_t at, int32_t len, int32_t vel)   /* a note of the answer (ms from its start) */
{
    if (an_n >= 16u || note < 24 || note > 108) return;
    if (len < 40) len = 40;
    an_note[an_n] = (uint8_t)note; an_vel[an_n] = (uint8_t)clamp(vel, 30, 120);
    an_at[an_n] = clamp(at, 0, 60000); an_end[an_n] = clamp(at + len, 0, 65000);
    an_n++;
}
static void ans_events(void)             /* the notes, at most 2 at once (a third ends the oldest), as on/off events */
{
    uint32_t i, j, k;
    for (i = 1; i < an_n; i++)           /* by start */
        for (j = i; j > 0 && an_at[j - 1] > an_at[j]; j--) {
            int32_t t; uint8_t b;
            t = an_at[j]; an_at[j] = an_at[j - 1]; an_at[j - 1] = t;
            t = an_end[j]; an_end[j] = an_end[j - 1]; an_end[j - 1] = t;
            b = an_note[j]; an_note[j] = an_note[j - 1]; an_note[j - 1] = b;
            b = an_vel[j]; an_vel[j] = an_vel[j - 1]; an_vel[j - 1] = b;
        }
    for (i = 0; i < an_n; i++) {
        uint32_t sounding = 0, oldest = 99;
        for (j = 0; j < i; j++)
            if (an_end[j] > an_at[i]) { sounding++; if (oldest == 99u) oldest = j; }
        if (sounding >= 2u) an_end[oldest] = an_at[i];   /* its voice goes to the new note */
        for (j = 0; j < i; j++)          /* the same note again: the old one ends first */
            if (an_note[j] == an_note[i] && an_end[j] > an_at[i]) an_end[j] = an_at[i];
    }
    for (i = 0; i < an_n; i++) {         /* (how many at once, now: for the tests) */
        uint32_t c = 1;
        for (k = 0; k < an_n; k++) if (k != i && an_at[k] <= an_at[i] && an_end[k] > an_at[i]) c++;
        if (c > ans_poly_max) ans_poly_max = c;
    }
    ui.ans_n = ui.ans_i = 0;
    for (i = 0; i < an_n && ui.ans_n + 2u <= 32u; i++) {
        ui.ans_note[ui.ans_n] = an_note[i]; ui.ans_on[ui.ans_n] = an_vel[i]; ui.ans_t[ui.ans_n++] = (uint16_t)an_at[i];
        ui.ans_note[ui.ans_n] = an_note[i]; ui.ans_on[ui.ans_n] = 0; ui.ans_t[ui.ans_n++] = (uint16_t)an_end[i];
    }
    an_n = 0;
}
static void ans_sort(void)
{
    uint32_t i, j;
    for (i = 1; i < ui.ans_n; i++)
        for (j = i; j > 0 && ui.ans_t[j - 1] > ui.ans_t[j]; j--) {
            uint16_t t = ui.ans_t[j]; uint8_t n = ui.ans_note[j], o = ui.ans_on[j];
            ui.ans_t[j] = ui.ans_t[j - 1]; ui.ans_note[j] = ui.ans_note[j - 1]; ui.ans_on[j] = ui.ans_on[j - 1];
            ui.ans_t[j - 1] = t; ui.ans_note[j - 1] = n; ui.ans_on[j - 1] = o;
        }
}
/* notes <-> degrees of the key it answers in (its song's, or the day's) */
static uint8_t ans_root(void) { return seq.st_singing ? seq.st_root_pc : ui.day_root; }
static PetMode ans_mode(void)
{
    uint8_t m = seq.st_singing ? seq.st_home_mode : ui.day_mode;
    return (PetMode)(m < PET_MODE_COUNT ? m : PET_MODE_IONIAN);
}
static int32_t deg_of(int32_t note)      /* the nearest degree (from the root near middle C) */
{
    int32_t d, best = 0, bd = 999, base = 60 + ans_root();
    for (d = -21; d <= 21; d++) {
        int32_t n = pet_music_degree_to_note(&pet_scales[ans_mode()], (uint8_t)base, (int16_t)d), e = n - note;
        if (e < 0) e = -e;
        if (e < bd) { bd = e; best = d; }
    }
    return best;
}
static int32_t note_of(int32_t d) { return pet_music_degree_to_note(&pet_scales[ans_mode()], (uint8_t)(60 + ans_root()), (int16_t)d); }
static void build_answer(int quick)
{
    int32_t i, n = ui.ph_n, d[8], on[8], len[8], vel[8], style;
    uint32_t r = rnd();
    for (i = 0; i < n; i++) { d[i] = deg_of(ui.ph_note[i]); on[i] = ui.ph_on[i]; len[i] = ui.ph_len[i] ? ui.ph_len[i] : 250; vel[i] = ui.ph_vel[i]; }
    style = quick || pet.stage == STAGE_BABY ? -1 : pet.stage == STAGE_TEEN ? 0 : pet.persona;
    if (!quick && rec.sandbox && ui.persona_preview) style = ui.persona_preview;   /* Sandbox: Preview: Adult answers too */
    ui.ans_n = ui.ans_i = 0;
    an_n = 0;
    if (style == -1) {                   /* a baby, or a quick echo: back as played (a baby sometimes slips) */
        if (!quick && pet.stage == STAGE_BABY && (r & 3u) == 0u) d[(r >> 4) % (uint32_t)n] += (r & 16u) ? 1 : -1;
    } else if (style == 0) {             /* a teen: moved up (a step or a third), or turned upside down */
        if (ui.trades & 1u) for (i = 0; i < n; i++) d[i] = 2 * d[0] - d[i];
        else for (i = 0; i < n; i++) d[i] += (r & 1u) ? 1 : 2;
    }
    if (style == 0 || style == GENRE_JAZZ_CAT || style == GENRE_JUNKYARD_FOLK || style == GENRE_CHIPTUNE ||
        style == GENRE_VELVET_CROONER) {  /* a question gets an answer: if yours ended up in the air, it comes home */
        int32_t last = ((d[n - 1] % 7) + 7) % 7;
        if (last != 0 && last != 2 && last != 4) d[n - 1] = d[n - 1] - last + (last >= 4 ? 7 : 0);
    }
    for (i = 0; i < n; i++) {
        int32_t note = note_of(d[i]), t = on[i], L = len[i], v = vel[i];
        switch (style) {
        case GENRE_JAZZ_CAT:             /* swung, with a chromatic step into each note */
            t = t + (i & 1 ? 60 : 0);
            if (i > 0) ans_add(note - 1, t - 90, 80, v - 20);
            ans_add(note, t, L, v);
            break;
        case GENRE_BLACK_METAL: {        /* an octave down, tremolo-picked, ending on the flat 2 */
            int32_t h, nt = note - 12 + (i == n - 1 ? 1 : 0);
            for (h = 0; h < 4; h++) ans_add(nt, t + h * 60, 50, v);
            break;
        }
        case GENRE_CLUB_DJ:              /* chops: your last two notes, stuttered */
            if (i >= n - 2) { int32_t h; for (h = 0; h < 3; h++) ans_add(note, (i - (n - 2)) * 360 + h * 120, 90, v); }
            break;
        case GENRE_JUNKYARD_FOLK:        /* in thirds, with a lilt */
            t = t * 9 / 8;
            ans_add(note, t, L, v);
            ans_add(note_of(d[i] + 2), t, L, v - 20);
            break;
        case GENRE_AMBIENT_SPACE:        /* stretched out, notes overlapping */
            ans_add(note, t * 2, L * 3, v - 15);
            break;
        case GENRE_CHIPTUNE: {           /* each note a quick arpeggio */
            int32_t h;
            for (h = 0; h < 3; h++) ans_add(note_of(d[i] + 2 * h), t + h * 70, 65, v);
            break;
        }
        case GENRE_VELVET_CROONER:       /* slower, every note held */
            ans_add(note, t * 3 / 2, L * 2 + 200, v - 10);
            break;
        default: ans_add(note, t, L, v); break;
        }
    }
    ans_events();
    ans_sort();
    answers++;
    ui.ans_start = ui.now + 220u;
}
static void trade_points(void)           /* what your phrase was like: a point toward that style */
{
    int32_t i, fast = 0, leap = 0, hold = 0, croon = 0, dark = 0, steady = 0;
    for (i = 0; i < ui.ph_n; i++) {
        if (i && ui.ph_on[i] - ui.ph_on[i - 1] < 130) fast = 1;
        if (i) { int32_t iv = ui.ph_note[i] - ui.ph_note[i - 1]; if (iv == 5 || iv == -5 || iv == 7 || iv == -7) leap = 1; }
        if (ui.ph_len[i] >= 1500u) hold = 1;
        else if (ui.ph_len[i] >= 350u && pet_music_note_in_mode(ui.ph_note[i], ans_root(), ans_mode())) croon = 1;
        if (pet.sickness >= 50u && (ui.ph_note[i] + 12u - ui.day_root) % 12u == 1u) dark = 1;   /* a flat 2 */
    }
    if (ui.ph_n >= 3) {                  /* the same note, evenly: a groove */
        int32_t gap = ui.ph_on[1] - ui.ph_on[0], ok = gap > 60;
        for (i = 1; i < ui.ph_n && ok; i++) {
            int32_t g = ui.ph_on[i] - ui.ph_on[i - 1];
            if (ui.ph_note[i] != ui.ph_note[0] || g * 10 < gap * 8 || g * 10 > gap * 12) ok = 0;
        }
        steady = ok;
    }
    if (ui.ph_chord) habit(H_JAZZ, 1);
    if (fast) habit(H_CHIP, 1);
    if (leap) habit(H_FOLK, 1);
    if (hold) habit(H_AMBIENT, 1);
    else if (croon) habit(H_VELVET, 1);
    if (dark) habit(H_METAL, 1);
    if (steady) habit(H_DJ, 1);
    {                                    /* and the style its answer was in: what it's becoming */
        uint8_t g = pet.stage == STAGE_ADULT ? pet.persona : leaning();
        if (g != GENRE_NONE) habit((uint32_t)(g - 1u), 1);
    }
}
static void trade_note_on(int32_t note, uint32_t held_n)
{
    if (ui.mode != MODE_HOME || ui.jam == JAM_BAND || ui.jam == JAM_DUET) return;
    if (ui.ans_n) trade_reset();         /* you came in over its answer: it stops and listens */
    if (ui.ph_n == 0) ui.ph_start = ui.now;
    if (held_n >= 3u) ui.ph_chord = 1;
    if (ui.ph_n >= 8u) return;
    ui.ph_note[ui.ph_n] = (uint8_t)note;
    ui.ph_vel[ui.ph_n] = 96;
    ui.ph_on[ui.ph_n] = (uint16_t)clamp((int32_t)(ui.now - ui.ph_start), 0, 65000);
    ui.ph_len[ui.ph_n] = 0;
    ui.ph_n++;
}
static void trade_note_off(int32_t note)
{
    int32_t i;
    for (i = (int32_t)ui.ph_n - 1; i >= 0; i--)
        if (ui.ph_note[i] == (uint8_t)note && !ui.ph_len[i]) {
            ui.ph_len[i] = (uint16_t)clamp((int32_t)(ui.now - ui.ph_start) - ui.ph_on[i], 1, 65000);
            break;
        }
    ui.ph_last_off = ui.now;
}
static void trade_step(void)
{
    if (ui.mode != MODE_HOME) { if (ui.ans_n || ui.ph_n) trade_reset(); return; }
    {
        uint32_t posted = 0;
        while (ui.ans_i < ui.ans_n && (int32_t)(ui.now - ui.ans_start) >= (int32_t)ui.ans_t[ui.ans_i] &&
               posted < 6u && kring_w - kring_r < RING - 16u) {   /* its answer (a few a frame, room left in the queue) */
            posted++;
            if (ui.ans_on[ui.ans_i]) post(EV_PET_ON, ui.ans_note[ui.ans_i], ui.ans_on[ui.ans_i]);
            else post(EV_PET_OFF, ui.ans_note[ui.ans_i], 0);
            ui.ans_i++;
        }
    }
    if (ui.ans_n && ui.ans_i >= ui.ans_n) ui.ans_n = ui.ans_i = 0;
    if (ui.ph_n && !ui.keys && ui.now - ui.ph_last_off >= beat_ms()) {   /* you paused: the phrase is done */
        if (ui.ph_n >= 2u && ui.jam == JAM_TRADE) {
            trade_points();
            ui.trade_streak = ui.now - ui.trade_at < 12000u ? ui.trade_streak + 1u : 1u;
            ui.trade_at = ui.now;
            ui.trades++;
            if (ui.trade_streak >= 4u) award(A_TRADING);
            build_answer(0);
        } else if (ui.ph_n >= 3u && ui.ph_n <= 5u && seq.st_singing && ui.jam == JAM_OFF && (rnd() & 1u))
            build_answer(1);             /* playing over its song: now and then a quick echo */
        ui.ph_n = 0;
        ui.ph_chord = 0;
    }
}
static void band_step(void)              /* Bandleader: your held chord, and how busy your comping is */
{
    uint32_t k, n = 0, busy = 0, i;
    uint16_t pcs = 0;
    static uint32_t prev_n, led_s;
    if (ui.jam != JAM_BAND || ui.mode != MODE_HOME) { if (seq.band_pcs) { pet_seq_band(&seq, 0, 0); seq_update(); } return; }
    for (k = 0; k < NKEYS; k++)
        if (ui.keys >> k & 1u) { n++; pcs = (uint16_t)(pcs | 1u << ((uint32_t)key_note(k) % 12u)); }
    if (n >= 2u) {
        if (prev_n < 2u) {               /* a new stab or pad began */
            ui.band_hits[ui.band_w++ % 8u] = ui.now;
        }
        ui.band_seen_at = ui.now;
        for (i = 0; i < 8u; i++) if (ui.band_hits[i] && ui.now - ui.band_hits[i] < 2500u) busy++;
        {
            int was = seq.band_pcs != 0;
            pet_seq_band(&seq, pcs, busy >= 4u ? 2u : (ui.now - ui.band_hits[(ui.band_w + 7u) % 8u] > 1500u ? 0u : 1u));
            if (!was) seq_update();      /* it starts playing, and keeps on while you lead */
        }
        if ((led_s += 16u) >= 1000u) { led_s = 0; if (rec.band_s < 255u && ++rec.band_s >= 30u) award(A_BANDLEADER); rec_dirty = 1; }
    } else if (seq.band_pcs && ui.now - ui.band_seen_at > 2000u) {   /* let go: back to its own songs */
        pet_seq_band(&seq, 0, 0);
        seq_update();
    }
    prev_n = n;
}

/* ------------------------------------------------------------------ the Walking Path (SEL + ENV) --- */
/* It sets off on a walk: home (I), then wandering (IV) or daydreaming (vi), on tiptoes waiting (V), and home (I).
 * Each stop's chord walks it on; it hums the stop's bass note, and its body shows the chord's pull. A baby needs
 * only two notes (the root and the third); a teen or adult, the whole chord. */
static uint16_t walk_need(void)
{
    uint8_t d = ui.walk_deg[ui.walk_step % 5u];
    uint16_t full = pet_chord_in_mode(ui.day_root, (PetMode)ui.day_mode, d, 3);
    if (pet.stage == STAGE_BABY) return (uint16_t)(1u << pet_degree_pc(ui.day_root, (PetMode)ui.day_mode, d) |
                                                    1u << pet_degree_pc(ui.day_root, (PetMode)ui.day_mode, d + 2));
    return full;
}
static const char *walk_name(uint8_t d)  /* where it is: the chord's pull, not its name */
{
    return d == 0 ? "HOME" : d == 3 ? "WANDERING" : d == 4 ? "WAITING ON TIPTOES" : d == 5 ? "DAYDREAMING" : "";
}
static void walk_hum(void)               /* it hums the stop's root, low */
{
    if (ui.walk_bass) post(EV_HOLD_OFF, ui.walk_bass, 0);
    ui.walk_bass = 36u + pet_degree_pc(ui.day_root, (PetMode)ui.day_mode, ui.walk_deg[ui.walk_step % 5u]);
    post(EV_HOLD_ON, ui.walk_bass, 64u);
}
static void walk_say(void)
{
    char t[28] = "";
    static const char *const RN[7] = {"I", "II", "III", "IV", "V", "VI", "VII"};
    uint8_t d = ui.walk_deg[ui.walk_step % 5u];
    if (!rec.musician) {                 /* (Musician mode: by ear and by its pose) */
        uint8_t r, q;
        text_set(t, "PLAY ");
        text_cat(t, RN[d]);
        if (pet_chord_name(pet_chord_in_mode(ui.day_root, (PetMode)ui.day_mode, d, 3), pet_degree_pc(ui.day_root, (PetMode)ui.day_mode, d), &r, &q)) {
            text_cat(t, ": ");
            text_cat(t, NOTE_NAME[r]);
            text_cat(t, pet_chord_suffix(q));
        }
    } else text_set(t, "PLAY ITS CHORD");
    hint(walk_name(d), t);
}
static void start_walk(void)
{
    uint8_t a = (rnd() & 1u) ? 3u : 5u;
    ui.walk_deg[0] = 0; ui.walk_deg[1] = a; ui.walk_deg[2] = a == 3u ? 5u : 3u; ui.walk_deg[3] = 4; ui.walk_deg[4] = 0;
    ui.walk_step = 1;                    /* (it starts at home: the first stop is the next) */
    ui.walk_armed = 1;
    ui.walk_miss = 0;
    ui.walk_bass = 0;
    ui.mode = MODE_WALK;
    seq_update();
    walk_hum();
    walk_say();
    app_say("A WALK", "PLAY EACH STOP'S CHORD");
}
static void walk_end(int done)
{
    if (ui.walk_bass) { post(EV_HOLD_OFF, ui.walk_bass, 0); ui.walk_bass = 0; }
    ui.lean = 0;
    go_home();
    if (!done) return;
    pet.happiness = stat_add(pet.happiness, ui.walk_miss ? 4 : 8);
    pet_dirty = 1;
    award(A_WALK);
    song_soon(70);
    app_say("HOME AGAIN", ui.walk_miss ? "A NICE WALK" : "NOT ONE WRONG TURN");
}
static void walk_step(void)
{
    uint32_t k, n = 0;
    uint16_t held = 0, need;
    uint8_t d;
    if (ui.mode != MODE_WALK) return;
    d = ui.walk_deg[ui.walk_step % 5u];
    ui.look_x = d == 3u ? 0.9f : 0.0f;   /* its pose: the chord's pull */
    ui.look_y = d == 5u ? -0.9f : 0.3f;
    ui.lean += ((d == 3u ? 10.0f : 0.0f) - ui.lean) * 0.1f;
    if (d == 4u) ui.tiptoe_until = ui.now + 100u;
    for (k = 0; k < NKEYS; k++)
        if (ui.keys >> k & 1u) { n++; held = (uint16_t)(held | 1u << ((uint32_t)key_note(k) % 12u)); }
    if (!n) { ui.walk_armed = 1; return; }
    need = walk_need();
    if (ui.walk_armed && (held & need) == need) {   /* that's the chord: on to the next stop */
        ui.walk_armed = 0;
        praise(1);
        if (++ui.walk_step >= 5u) { walk_end(1); return; }
        walk_hum();
        walk_say();
    } else if (ui.walk_armed && n >= 2u && !ui.walk_bad_at) ui.walk_bad_at = ui.now;
    if (ui.walk_bad_at && ui.now - ui.walk_bad_at > 700u) {   /* a chord held a while, not this one */
        ui.walk_bad_at = 0;
        if (ui.walk_armed) { ui.walk_miss++; ui.squash = 0.4f; }
    }
}

/* ------------------------------------------------------------------ Chord Sandwiches (SEL + LFO) --- */
/* It (or a friend) holds a shell: a root and its fifth. Its face says what the middle should be: sunny (a major
 * third), rainy (a minor third), and as it grows, funky (a flat seven), dreamy (a major seven), curious (a fourth).
 * One key fills the sandwich, and one semitone changes the whole mood. Six sandwiches. */
static const uint8_t SW_IV[5] = {4, 3, 10, 11, 5};
static const char *const SW_MOOD[5] = {"SUNNY", "RAINY", "FUNKY", "DREAMY", "CURIOUS"};
static uint32_t sw_moods(void) { return pet.stage == STAGE_BABY ? 2u : pet.stage == STAGE_TEEN ? 3u : 5u; }
static void sw_shell(int on)
{
    uint32_t r = 48u + ui.sw_root;
    if (on) { post(EV_HOLD_ON, r, 70u); post(EV_HOLD_ON, r + 7u, 60u); }
    else { post(EV_HOLD_OFF, r, 0); post(EV_HOLD_OFF, r + 7u, 0); }
}
static void sw_next(void)
{
    char t[28] = "";
    if (ui.sw_round) sw_shell(0);
    if (ui.sw_round >= 6u) {             /* six: done */
        go_home();
        pet.happiness = stat_add(pet.happiness, (int32_t)ui.sw_score * 2);
        pet_dirty = 1;
        if (ui.sw_score >= 5u) award(A_SANDWICH);
        int_text(ui.sw_score, t);
        text_cat(t, " OF 6 ON THE FIRST BITE");
        app_say("ALL EATEN", t);
        return;
    }
    ui.sw_round++;
    ui.sw_root = pet_degree_pc(ui.day_root, (PetMode)ui.day_mode, (int16_t)(rnd() % 7u));
    ui.sw_want = (uint8_t)(rnd() % sw_moods());
    ui.sw_first = 1;
    sw_shell(1);
    text_set(t, "MAKE IT ");
    text_cat(t, SW_MOOD[ui.sw_want]);
    hint(t, rec.musician ? "ONE KEY: THE FILLING" : "ONE OF THE LIT KEYS");
}
static void start_sandwich(void)
{
    ui.mode = MODE_SANDWICH;
    ui.sw_round = 0;
    ui.sw_score = 0;
    ui.sw_next_at = 0;
    seq_update();
    app_say("CHORD SANDWICHES", "A ROOT, A FIFTH: YOU FILL IT");
    sw_next();
}
static void sw_key(int32_t note)
{
    uint32_t rel = ((uint32_t)note + 12u - ui.sw_root) % 12u, i;
    if (ui.mode != MODE_SANDWICH || ui.sw_next_at) return;
    if (rel == SW_IV[ui.sw_want]) {      /* filled: the whole chord, in its mood */
        if (ui.sw_first) ui.sw_score++;
        post(EV_PET_ON, 60u + ui.sw_root + rel, 80u);
        ui.sw_fill_off_at = ui.now + 900u;
        praise(1);
        app_say(SW_MOOD[ui.sw_want], "THAT'S THE ONE");
        ui.sw_next_at = ui.now + 1400u;
        return;
    }
    ui.sw_first = 0;
    for (i = 0; i < sw_moods(); i++)
        if (rel == SW_IV[i]) { app_say("THAT'S", SW_MOOD[i]); return; }   /* another mood: hear the difference */
    ui.squash = 0.4f;
    app_say("HMM?", "NOT A FILLING");
}
static void sandwich_step(void)
{
    if (ui.sw_fill_off_at && (int32_t)(ui.now - ui.sw_fill_off_at) >= 0) {
        post(EV_PET_OFF, 60u + ui.sw_root + SW_IV[ui.sw_want], 0);
        ui.sw_fill_off_at = 0;
    }
    if (ui.mode != MODE_SANDWICH) return;
    if (ui.sw_next_at && (int32_t)(ui.now - ui.sw_next_at) >= 0) { ui.sw_next_at = 0; sw_next(); }
}

/* ------------------------------------------------------------------ calling birds --- */
/* Play a bird's call, alone (a breath of quiet before and after), and that bird comes to the window and answers.
 * Calls are shapes, so any key works: only the intervals (and for some, the register) matter. */
typedef struct { const char *name, *call; uint8_t n; int8_t iv[3]; uint8_t reg, night, fast; } bird_t;   /* reg: 1 high, 2 low */
static const bird_t BIRDS[6] = {
    {"CHICKADEE", "HIGH: A NOTE, A STEP DOWN", 1, {-2}, 1, 0, 0},
    {"MOURNING DOVE", "UP A 4TH, BACK, AND AGAIN", 3, {5, -5, 0}, 0, 0, 0},
    {"STELLER'S JAY", "ONE NOTE, FOUR TIMES, QUICK", 3, {0, 0, 0}, 0, 0, 1},
    {"OWL", "LOW: DOWN A MINOR 3RD (NIGHT)", 1, {-3}, 2, 1, 0},
    {"CARDINAL", "HIGH: UP A 5TH", 1, {7}, 1, 0, 0},
    {"LOON", "UP AN OCTAVE (NIGHT)", 1, {12}, 0, 1, 0},
};
static void birds_key(int32_t note)
{
    if (ui.mode != MODE_HOME || ui.ev || ui.jam == JAM_TRADE) { ui.cb_n = 0; return; }
    if (ui.cb_n && ui.now - ui.cb_last_on > 1200u) ui.cb_n = 0;   /* a new phrase */
    if (!ui.cb_n && ui.cb_last_off && ui.now - ui.cb_last_off < 700u && ui.keys) return;   /* (not after a run of notes) */
    if (ui.cb_n >= 6u) { ui.cb_n = 6u; return; }
    if (!ui.cb_n) ui.cb_t[0] = 0;
    ui.cb_note[ui.cb_n] = (uint8_t)note;
    ui.cb_t[ui.cb_n] = (uint16_t)clamp(ui.cb_n ? (int32_t)(ui.now - ui.cb_last_on) : 0, 0, 65000);
    ui.cb_n++;
    ui.cb_last_on = ui.now;
}
static void birds_step(void)
{
    uint32_t b, i;
    if (!ui.cb_n || ui.keys || ui.now - ui.cb_last_on < 900u) return;
    for (b = 0; b < 6u; b++) {           /* which call was that? */
        const bird_t *d = &BIRDS[b];
        int ok = ui.cb_n == d->n + 1u;
        for (i = 0; ok && i < d->n; i++) {
            if ((int32_t)ui.cb_note[i + 1] - (int32_t)ui.cb_note[i] != d->iv[i]) ok = 0;
            if (d->fast && ui.cb_t[i + 1] > 280u) ok = 0;
        }
        for (i = 0; ok && i < ui.cb_n; i++) {
            if (d->reg == 1u && ui.cb_note[i] < 70u) ok = 0;
            if (d->reg == 2u && ui.cb_note[i] > 62u) ok = 0;
        }
        if (!ok) continue;
        ui.cb_n = 0;
        if (!has_view()) { app_say("NO WINDOW HERE", "TRY ANOTHER ROOM"); return; }
        if (d->night && !night()) { app_say("IT'S DAYTIME", "THAT ONE COMES AT NIGHT"); return; }
        event_start(b == 3u ? EVT_OWL : EVT_BIRD);
        {                                /* it answers with your call, in its own register */
            int32_t base = ui.cb_note[0];
            while (b != 3u && base < 72) base += 12;
            while (b == 3u && base > 60) base -= 12;
            ui.call[0] = (uint8_t)base;
            for (i = 0; i < d->n; i++) ui.call[i + 1] = (uint8_t)clamp((int32_t)ui.call[i] + d->iv[i], 24, 108);
            ui.call_n = (uint8_t)(d->n + 1u);
            ui.bird_called = (uint8_t)(b + 1u);
            call_sing();
            hint(d->name, "IT HEARD YOUR CALL");
        }
        return;
    }
    ui.cb_n = 0;
}
static const char *bird_name(void) { return ui.bird_called ? BIRDS[(ui.bird_called - 1u) % 6u].name : ""; }
static void bird_answered(void)          /* (from the event: the called bird has sung its answer) */
{
    uint32_t b = ui.bird_called - 1u;
    ui.bird_called = 0;
    rec.birds = (uint8_t)(rec.birds | 1u << b);
    rec_dirty = 1;
    pet.happiness = stat_add(pet.happiness, 4);
    pet_dirty = 1;
    if (rec.birds == 0x3Fu) award(A_BIRDER);
}

/* ------------------------------------------------------------------ the Town Clock (SEL + REC) --- */
/* Twelve keys round a clock, a fifth apart (C at the top, G at one o'clock, F at eleven). It can only hop one fifth
 * at a time: play the next root up a fifth to hop clockwise, down a fifth (up a fourth) to hop back. A firefly waits
 * a few stops away; three fireflies. It drones each key it reaches. */
static uint8_t clk_station(uint8_t pc) { return (uint8_t)((pc * 7u) % 12u); }   /* where a key sits (7 is its own inverse) */
static void clk_drone(void)
{
    if (ui.clk_drone) post(EV_HOLD_OFF, ui.clk_drone, 0);
    ui.clk_drone = 48u + ui.clk_cur;
    post(EV_HOLD_ON, ui.clk_drone, 60u);
}
static int clk_dir(void)                 /* the shorter way to the firefly: +1 clockwise, -1 back */
{
    int32_t d = ((int32_t)clk_station(ui.clk_target) - (int32_t)clk_station(ui.clk_cur) + 12) % 12;
    return d <= 6 ? 1 : -1;
}
static uint32_t clk_dist(void)
{
    int32_t d = ((int32_t)clk_station(ui.clk_target) - (int32_t)clk_station(ui.clk_cur) + 12) % 12;
    return (uint32_t)(d <= 6 ? d : 12 - d);
}
static void clk_say(void)
{
    char t[28] = "";
    uint8_t next = (uint8_t)((ui.clk_cur + (clk_dir() > 0 ? 7u : 5u)) % 12u);
    if (!rec.musician) {
        text_set(t, "HOP: ");
        text_cat(t, NOTE_NAME[next]);
        text_cat(t, clk_dir() > 0 ? " (UP A 5TH)" : " (DOWN A 5TH)");
    } else text_set(t, "A 5TH AT A TIME");
    hint("FIND THE FIREFLY", t);
}
static void clk_round(void)
{
    uint32_t lo = pet.stage == STAGE_BABY ? 1u : pet.stage == STAGE_TEEN ? 2u : 3u, span = pet.stage == STAGE_ADULT ? 3u : 2u;
    uint32_t far = lo + rnd() % span;
    int32_t st = (int32_t)clk_station(ui.clk_cur) + ((rnd() & 1u) ? (int32_t)far : -(int32_t)far);
    st = (st + 12) % 12;
    ui.clk_target = (uint8_t)((st * 7) % 12);   /* the key at that station */
    ui.clk_best = (uint8_t)clk_dist();
    ui.clk_hops = 0;
    ui.clk_round++;
    clk_say();
}
static void start_clock(void)
{
    ui.mode = MODE_CLOCK;
    ui.clk_cur = ui.day_root;
    ui.clk_round = 0;
    ui.clk_drone = 0;
    ui.clk_next_at = 0;
    rec.clock_seen = (uint16_t)(rec.clock_seen | 1u << ui.clk_cur);
    seq_update();
    clk_drone();
    app_say("THE TOWN CLOCK", "ONE 5TH AT A TIME");
    clk_round();
}
static void clk_end(void)
{
    if (ui.clk_drone) { post(EV_HOLD_OFF, ui.clk_drone, 0); ui.clk_drone = 0; }
    go_home();
    pet.happiness = stat_add(pet.happiness, 6);
    pet_dirty = 1;
    song_soon(60);
    app_say("BACK FROM TOWN", "THREE FIREFLIES");
}
static void clk_key(int32_t note)
{
    uint32_t pc = (uint32_t)note % 12u;
    if (ui.mode != MODE_CLOCK || ui.clk_next_at) return;
    if (pc == (ui.clk_cur + 7u) % 12u || pc == (ui.clk_cur + 5u) % 12u) {   /* a hop, one way or the other */
        ui.clk_cur = (uint8_t)pc;
        ui.clk_hops++;
        if (!rec.calm) ui.bob = 1.0f;
        rec.clock_seen = (uint16_t)(rec.clock_seen | 1u << pc);
        rec_dirty = 1;
        if (rec.clock_seen == 0xFFFu) award(A_FULL_CIRCLE);
        clk_drone();
        if (pc == ui.clk_target) {       /* the firefly */
            praise(ui.clk_hops <= ui.clk_best);
            chime();
            app_say("A FIREFLY!", ui.clk_hops <= ui.clk_best ? "THE SHORTEST WAY" : "GOT IT");
            if (ui.clk_round >= 3u) ui.clk_next_at = ui.now + 1500u;
            else clk_round();
        } else clk_say();
    } else ui.squash = 0.3f;             /* not a fifth away: it can't hop there */
}
static void town_clock_step(void)
{
    if (ui.mode == MODE_CLOCK && ui.clk_next_at && (int32_t)(ui.now - ui.clk_next_at) >= 0) { ui.clk_next_at = 0; clk_end(); }
}

/* ------------------------------------------------------------------ Pivot Portals --- */
/* A friend arrives humming in a neighbouring key (a fifth up, or down). Bridge into it: a chord the two keys share
 * (the pivot), then the new key's V, then its I. Then you're both in the friend's key for the rest of the visit. */
static uint16_t pivot_common(void)       /* the first chord (a triad of the day's mode) both keys share, as pitch classes */
{
    int16_t d;
    uint16_t a = pet_music_pc_mask(ui.day_root, (PetMode)ui.day_mode), b = pet_music_pc_mask(ui.pivot_key, (PetMode)ui.day_mode);
    for (d = 1; d < 7; d++) {
        uint16_t ch = pet_chord_in_mode(ui.day_root, (PetMode)ui.day_mode, d, 3);
        if ((ch & a) == ch && (ch & b) == ch && pet_degree_pc(ui.day_root, (PetMode)ui.day_mode, d) != ui.pivot_key) return ch;
    }
    return 0;
}
static uint16_t pivot_v(void)            /* the new key's V, major */
{
    uint8_t r = (uint8_t)((ui.pivot_key + 7u) % 12u);
    return (uint16_t)(1u << r | 1u << (r + 4u) % 12u | 1u << (r + 7u) % 12u);
}
static void pivot_say(void)
{
    char t[28] = "";
    static const char *const STEP[3] = {"A CHORD YOU BOTH KNOW", "ITS KEY'S V", "ITS KEY'S I: HOME"};
    if (ui.pivot < 1u || ui.pivot > 3u) return;
    text_set(t, "BRIDGE: ");
    text_cat(t, rec.musician ? "BY EAR" : STEP[ui.pivot - 1u]);
    hint("A FRIEND'S KEY", t);
}
static void pivot_start(void)
{
    char t[28] = "";
    ui.pivot_key = (uint8_t)((ui.day_root + ((rnd() & 1u) ? 7u : 5u)) % 12u);
    ui.pivot = 1;
    ui.key_moved = 0;
    if (!pivot_common()) { ui.pivot = 0; return; }   /* (a mode with no shared chord there: no portal) */
    post(EV_HOLD_ON, 60u + ui.pivot_key, 60u);       /* it hums its key */
    post(EV_HOLD_OFF, 60u + ui.pivot_key, 0);
    text_set(t, "IT HUMS IN ");
    text_cat(t, NOTE_NAME[ui.pivot_key]);
    app_say("A FRIEND'S KEY", t);
    pivot_say();
}
static void pivot_chord(uint8_t root, uint16_t pcs)
{
    if (!ui.pivot || ui.pivot > 3u || ui.mode != MODE_HOME || !ui.visitor) return;
    if (ui.pivot == 1u) {
        uint16_t a = pet_music_pc_mask(ui.day_root, (PetMode)ui.day_mode), b = pet_music_pc_mask(ui.pivot_key, (PetMode)ui.day_mode);
        if ((pcs & a) == pcs && (pcs & b) == pcs && root != ui.pivot_key) { ui.pivot = 2; pivot_say(); }
    } else if (ui.pivot == 2u && root == (ui.pivot_key + 7u) % 12u) { ui.pivot = 3; pivot_say(); }
    else if (ui.pivot == 3u && root == ui.pivot_key) {   /* home, in its key: the keys meet */
        ui.pivot = 4;
        ui.key_moved = 1;
        seq_update();
        praise(1);
        chime();
        hint(0, 0);
        pet.happiness = stat_add(pet.happiness, 6);
        pet_dirty = 1;
        award(A_PIVOT);
        song_soon(80);
        app_say("THE KEYS MEET", "IN ITS KEY, FOR THE VISIT");
    }
}

static void key_down(uint32_t k, uint32_t held_now)
{
    int32_t note = key_note(k);
    ui.key_at[k] = ui.now;
    if (ui.mode == MODE_SLEEP) {         /* a high key wakes it; low keys keep the lullaby going */
        if (note >= 60) wake();
    }
    post(EV_ON, (uint32_t)note, 100u);
    ui.key_sounding[k] = (uint8_t)note;
    if (ui.jam == JAM_DUET && ui.mode == MODE_HOME) {   /* the duet: it sings a harmony to each note you play */
        ui.harm[k] = harmony_note((uint32_t)note);
        post(EV_PET_ON, ui.harm[k], 84u);
    }
    rec.notes++;
    rec_dirty = 1;
    if (rec.notes == 1000u) award(A_NOTES1K);
    if (rec.notes == 10000u) award(A_NOTES10K);
    if (ui.mode != MODE_SLEEP) {         /* it listens: a nod, and a note floats up from your speaker */
        if (!rec.calm) ui.bob = 1.0f;
        ui.fly[ui.fly_w % 8u].x = (int16_t)(rec.inst == PV_SRC_ITS_VOICE ? 0 : 24);
        ui.fly[ui.fly_w % 8u].y = 0;
        ui.fly[ui.fly_w % 8u].age = 1;
        ui.fly[ui.fly_w % 8u].kind = (uint8_t)(note % 4);
        ui.fly_w++;
    }
    pet_seq_user_activity(&seq);         /* the accompaniment lock: its melody holds still under yours */
    ui.look_x = ((float)k - 13.0f) / 13.0f;   /* it looks at the key you play */
    ui.look_y = 0.6f;
    habits_on_key(note, held_now);
    if (ui.now - last_key_at > 30000u && ui.mode == MODE_HOME) react(FACE_SURPRISE, 600u);   /* oh! you're back */
    last_key_at = ui.now;
    harmony_key(note);
    trade_note_on(note, popcount(held_now));
    birds_key(note);
    if (ui.mode == MODE_SANDWICH) sw_key(note);
    if (ui.mode == MODE_CLOCK) clk_key(note);
    /* the lullaby: slow, low, legato */
    if (note < 60 && ui.last_note >= 0 && ui.last_note < 60 && ui.now - ui.last_on_at >= 350u &&
        ((ui.keys >> ui.last_key & 1u) || ui.now - ui.last_off_at < 150u))   /* still held (legato), or just let go */
        ui.lull++;
    else
        ui.lull = note < 60 ? 1u : 0u;
    ui.last_note = note;
    ui.last_key = k;
    ui.last_on_at = ui.now;
    events_key((uint32_t)note, 0, 1);
    switch (ui.mode) {
    case MODE_FEED: feed_note((uint32_t)note); break;
    case MODE_DINER: diner_note((uint32_t)note, k); break;
    case MODE_HURDLE: hurdle_key(1); break;
    case MODE_TANTRUM: tantrum_tap(); break;
    case MODE_BOUNCE:
        if (ui.phase < 4u) break;       /* (still listening) */
        if (!ui.first_key_set) { ui.first_key_set = 1; ui.first_key = note; }
        else if (note != ui.first_key) bounce_answer(note > ui.first_key, ui.first_key, note);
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
        if (ui.lull >= 4u) {
            fall_asleep("A LULLABY");
            rec.lullabies++;
            award(A_LULLABY);
        }
        break;
    }
    default: break;
    }
}

static void key_up(uint32_t k)
{
    uint32_t held = ui.now - ui.key_at[k];
    uint32_t note = ui.key_sounding[k];  /* the note it started, whatever the octave is now */
    post(EV_OFF, note, 0);
    if (ui.harm[k]) { post(EV_PET_OFF, ui.harm[k], 0); ui.harm[k] = 0; }
    events_key(note, held, 0);
    trade_note_off((int32_t)note);
    ui.cb_last_off = ui.now;
    if (held >= 1500u) habit(H_AMBIENT, 2);  /* long pads */
    else if (held >= 350u && seq.st_singing && !(ui.keys & ~(1u << k)) &&
             pet_music_note_in_mode((uint8_t)note, seq.st_root_pc, (PetMode)seq.st_mode))
        habit_key(H_VELVET, 1);          /* crooning along: a held, single note in its song's key while it sings */
    ui.last_off_at = ui.now;
    ui.last_note_dur = held;
    if (ui.mode == MODE_HURDLE) hurdle_key(0);
}

static const char *const LOOK_NAME[6] = {"ITS OWN", "MOSS", "CORAL", "BUTTER", "SLATE", "PLUM"};
static const char *const WEATHER_NAME[4] = {"CLEAR", "FOG", "RAIN", "SNOW"};
static void voice_text(int32_t v, char *t)
{
    text_set(t, v == 0 ? "ITS OWN" : v > 0 ? "HIGHER +" : "LOWER ");
    if (v) { char n[6]; int_text(v, n); text_cat(t, n); }
}
static void turned(uint32_t enc, int32_t d)
{
    char t[24];
    int sel = (int)(ui.btn >> B_SEL & 1u);   /* SEL + a knob: its sound; the knob alone: how things look */
    if (enc >= EN_K1 && enc <= EN_K4) ui.knob_turns += d < 0 ? -d : d;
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
    if (ui.mode == MODE_BOUNCE) { bounce_answer(d > 0, -1, -1); return; }
    if (ui.mode == MODE_SOUND) {         /* PRESETS: which row; SELECT: change it */
        if (enc == EN_PRESET) {
            ui.cursor = (uint8_t)clamp(ui.cursor + d, 0, (int32_t)SND_ROWS - 1);
            snd_armed = 0;
            sound_say();
        } else if (enc == EN_SELECT) sound_change(d);
        return;
    }
    if (ui.mode == MODE_SETTINGS) {      /* PRESETS: which setting; SELECT: change it */
        if (enc == EN_PRESET) {
            ui.cursor = (uint8_t)clamp(ui.cursor + d, 0, (int32_t)set_count() - 1);
            ui.erase_armed = 0;
            setting_say();
        }
        else if (enc == EN_SELECT) setting_change(d);
        return;
    }
    if (ui.mode == MODE_TROPHY) {        /* SELECT: the page; PRESETS: the award or instrument */
        if (enc == EN_SELECT) { ui.page = (uint8_t)((ui.page + 5u + (d > 0 ? 1u : 4u)) % 5u); ui.cursor = 0; }
        else if (enc == EN_PRESET) ui.cursor = (uint8_t)clamp(ui.cursor + d, 0, ui.page == 0 ? A_COUNT - 1 : 31);
        trophy_say();
        return;
    }
    if (enc == EN_PRESET && (ui.btn >> B_SEL & 1u)) {   /* SEL + PRESETS: what your keys play */
        uint8_t src[PV_INSTRUMENTS + 1 + 4 * ENGINE_COUNT];
        uint32_t n = sources(src), i, at = 0;
        char nm[28];
        for (i = 0; i < n; i++) if (src[i] == rec.inst) at = i;
        at = (at + n + (d > 0 ? 1u : n - 1u)) % n;
        rec.inst = src[at];
        rec_dirty = 1;
        ui.save_at = ui.now + 3000u;
        post(EV_PLAYER, rec.inst, 0);
        source_name(rec.inst, nm);
        app_say(rec.inst == PV_SRC_ITS_VOICE ? "YOU PLAY ITS VOICE" : "YOU PLAY", rec.inst == PV_SRC_ITS_VOICE ? pv_preset_name(pet.engine, pet.preset) : nm);
        return;
    }
    switch (enc) {
    case EN_SELECT:                      /* the town: visit its rooms; SEL + SELECT: the theme pack */
        if (ui.btn >> B_SEL & 1u) {
            pet.theme = (uint8_t)((pet.theme + art_count() + (d > 0 ? 1u : art_count() - 1u)) % art_count());
            art_select(pet.theme);
            pet_dirty = 1;
            ui.save_at = ui.now + 3000u;
            app_say("THEME", art_name(pet.theme));
            break;
        }
        pet.room = (uint8_t)((pet.room + 8u + (d > 0 ? 1u : 7u)) % 8u);
        pet_dirty = 1;
        app_say("ROOM", ROOM_NAME[pet.room]);
        rec.rooms |= (uint8_t)(1u << pet.room);
        rec_dirty = 1;
        if (rec.rooms == 0xFFu) award(A_EXPLORER);
        break;
    case EN_PRESET:                      /* the voice: Preset DNA */
        pet.preset = (uint8_t)((pet.preset + PV_PRESETS + (d > 0 ? 1u : PV_PRESETS - 1u)) % PV_PRESETS);
        post(EV_SPECIES, pet.engine, pet.preset);
        pet_dirty = 1;
        app_say("VOICE", pv_preset_name(pet.engine, pet.preset));
        break;
    case EN_ALGO:                        /* the tempo; SEL + ALGORITHM: your instrument's tone */
        if (sel) {
            rec.tone = (uint8_t)clamp(rec.tone + d * 4, 0, 127);
            rec_dirty = 1;
            post(EV_TONE, rec.tone, 0);
            int_text(rec.tone * 100 / 127, t);
            text_cat(t, rec.tone < 43u ? "% (DARKER)" : rec.tone > 85u ? "% (BRIGHTER)" : "%");
            app_say("YOUR TONE", t);
            break;
        }
        ui.bpm = (uint16_t)clamp(ui.bpm + d * 2, 50, 200);
        int_text(ui.bpm, t);
        text_cat(t, " BPM");
        app_say("TEMPO", t);
        break;
    case EN_K1:                          /* its colour; SEL + KNOB 1: mutation (how far its melodies wander) */
        if (sel) {
            ui.chaos = (uint8_t)clamp(ui.chaos + d * 8, 0, 255);
            int_text(ui.chaos * 100 / 255, t);
            text_cat(t, ui.chaos >= 230u ? "% (WATCH OUT)" : "%");
            app_say("MUTATION", t);
            break;
        }
        pet.fur_look = (uint8_t)((pet.fur_look + 6u + (d > 0 ? 1u : 5u)) % 6u);
        pet_dirty = 1;
        app_say("ITS COLOUR", LOOK_NAME[pet.fur_look]);
        break;
    case EN_K2:                          /* the sweep: Bellows inflates, gremlins pop; SEL + KNOB 2: its voice */
        if (sel) {
            pet.voice = (int8_t)clamp(pet.voice + d, -6, 6);
            pet_dirty = 1;
            voice_text(pet.voice, t);
            app_say("ITS VOICE", t);
            say(0, 2, PV_SAY_STATEMENT);
            break;
        }
        ui.inflate = fm_clampf(ui.inflate + (float)d * 0.04f, -0.25f, 0.3f);
        if (d > 0 && ui.gremlins && (ui.sweep += d) >= 8) {
            ui.sweep = 0;
            pop_gremlin("SWEPT AWAY");
        }
        break;
    case EN_K3:                          /* the weather outside; SEL + KNOB 3: the friend's voice */
        if (sel) {
            if (!ui.visitor) { app_say("NO FRIEND OVER", "ARP RINGS ONE"); break; }
            rec.friend_voice[ui.visitor - 1u] = (int8_t)clamp(rec.friend_voice[ui.visitor - 1u] + d, -6, 6);
            rec_dirty = 1;
            voice_text(rec.friend_voice[ui.visitor - 1u], t);
            app_say("FRIEND'S VOICE", t);
            say(1, 2, PV_SAY_STATEMENT);
            break;
        }
        pet.weather = (uint8_t)((pet.weather + 4u + (d > 0 ? 1u : 3u)) % 4u);
        pet_dirty = 1;
        post(EV_RAIN, pet.weather == 2u ? 45u : 0u, 0);
        app_say("OUTSIDE", WEATHER_NAME[pet.weather]);
        break;
    case EN_K4:                          /* the friend's colour; SEL + KNOB 4: the echo */
        if (sel) {
            rec.echo = (uint8_t)clamp(rec.echo + d * 4, 0, 127);
            rec_dirty = 1;
            post(EV_ECHO, rec.echo, 0);
            int_text(rec.echo * 100 / 127, t);
            text_cat(t, "%");
            app_say("ECHO", t);
            break;
        }
        if (!ui.visitor) { app_say("NO FRIEND OVER", "ARP RINGS ONE"); break; }
        rec.friend_look[ui.visitor - 1u] = (uint8_t)((rec.friend_look[ui.visitor - 1u] + 6u + (d > 0 ? 1u : 5u)) % 6u);
        rec_dirty = 1;
        app_say("FRIEND'S COLOUR", LOOK_NAME[rec.friend_look[ui.visitor - 1u]]);
        break;
    default: break;
    }
    if (enc >= EN_K1 && enc <= EN_K4) ui.zoom_until = ui.now + 1500u;   /* the caption zooms while you turn (each turn: 1.5 s more) */
    if (ui.knob_turns >= 4) { habit(H_DJ, 1); ui.knob_turns = 0; }
    if (enc != EN_ALGO || sel) ui.save_at = ui.now + 3000u;   /* what you set is kept, once you leave the knob */
    seq_update();
}

static void pressed(uint32_t b)
{
    if (b == B_GLO && (ui.mode == MODE_HOME || ui.mode == MODE_HATCH)) {   /* GLO: the settings; SEL + GLO: your sounds */
        if (ui.btn >> B_SEL & 1u) sound_open();
        else settings_open();
        return;
    }
    if (ui.mode == MODE_SOUND) {
        if (b == B_EDIT && ui.cursor == SND_ROWS - 1u && snd_armed && (int32_t)(ui.now - snd_armed) < 0) {
            if (snd_slot == MIX_SLOT) { rec.mix_edited = 0; pv_mix_revert(); }
            else {
                rec.snd_edited = (uint16_t)(rec.snd_edited & ~(1u << snd_slot));
                sound_apply(snd_slot);
            }
            rec_dirty = 1;
            snd_armed = 0;
            app_say("REVERTED", snd_slot == MIX_SLOT ? "THE MIX" : pv_preset_name(snd_slot / PV_PRESETS, snd_slot % PV_PRESETS));
        } else if (b == B_HOME || b == B_SAVE || b == B_GLO) {   /* back, your sounds kept */
            rec_save();
            post(EV_PLAYER, rec.inst, 0);
            ui.mode = ui.back_mode == MODE_HATCH ? MODE_HATCH : MODE_HOME;
            ui.back_mode = 0;
            seq_update();
            app_say(ui.mode == MODE_HATCH ? "CHOOSE AN EGG" : "BACK HOME", "YOUR SOUNDS ARE KEPT");
        }
        return;
    }
    if (ui.mode == MODE_HATCH) {
        if (b == B_PLAY || b == B_SAVE) hatch();
        return;
    }
    if (ui.mode == MODE_SETTINGS && b == B_EDIT && set_row(ui.cursor) == SET_ERASE && ui.erase_armed &&
        (int32_t)(ui.now - ui.erase_armed) < 0) {   /* Erase everything: the pet, the awards, the records, the settings */
        post(EV_ALL_OFF, 0, 0);
        rec_defaults();
        rec_save();
        sound_apply_all();               /* your sound edits too: every preset as made */
        pet_defaults();
        pet_save();
        PET_FAR(pv_player)(rec.inst);
        post(EV_PLAYER, rec.inst, 0);
        post(EV_ECHO, rec.echo, 0);
        post(EV_TONE, rec.tone, 0);
        post(EV_RAIN, 0, 0);
        art_select(pet.theme);
        ui.visitor = ui.frenzy = ui.auto_visit = 0;
        ui.jam = 0;
        post(EV_VISITOR, ENGINE_COUNT, 0);
        ui.ev = EV_NONE;
        ui.ev_at = ui.song_at = 0;
        ui.chaos = 64;
        ui.persona_preview = 0;
        ui.gremlins = 0;
        ui.erase_armed = 0;
        ui.back_mode = 0;
        ui.mode = MODE_HATCH;
        hint(0, 0);
        new_day();
        seq_update();
        app_say("ALL ERASED", "A NEW EGG WAITS");
        return;
    }
    if (ui.mode == MODE_SETTINGS) {      /* HOME, SAVE or GLO: back, the settings kept */
        if (b == B_HOME || b == B_SAVE || b == B_GLO) {
            rec_save();
            if (pet.hatched && pet_dirty) pet_save();
            ui.mode = ui.back_mode == MODE_HATCH ? MODE_HATCH : MODE_HOME;
            ui.back_mode = 0;
            seq_update();
            app_say(ui.mode == MODE_HATCH ? "CHOOSE AN EGG" : "BACK HOME", "");
        }
        return;
    }
    if (ui.mode == MODE_TROPHY) {        /* HOME (or SEL + HOME): back to the cabin */
        if (b == B_HOME || b == B_SAVE) { ui.mode = MODE_HOME; seq_update(); app_say("BACK HOME", ""); }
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
        if ((ui.btn >> B_SEL & 1u) && !rec.sandbox) { app_say("SANDBOX MODE ONLY", "SETTINGS: GLO"); break; }
        if (ui.btn >> B_SEL & 1u) {      /* SEL + PLAY (Sandbox mode): the next kind of event, now */
            uint32_t e = ui.ev_next_demo % (EVT_COUNT - 1u) + 1u;
            ui.ev_next_demo++;
            if (ui.ev) event_end(0, 0);
            if (e == EVT_FRIEND && ui.visitor) friend_door(0);
            event_start(e);
            break;
        }
        pet_seq_inspire_now(&seq);
        app_say("SING!", "A STRIKE OF INSPIRATION");
        break;
    case B_SEQ:                          /* the duet: it harmonises with you; SEL + SEQ: the interval */
        if (ui.btn >> B_SEL & 1u) {
            rec.harmony = (uint8_t)((rec.harmony + 1u) % HARM_COUNT);
            rec_dirty = 1;
            ui.save_at = ui.now + 3000u;
            ui.jam = JAM_DUET;
            app_say("DUET HARMONY", rec.harmony ? HARM_NAME[rec.harmony] : HARM_NAME[harmony_kind()]);
            break;
        }
        ui.jam = (uint8_t)((ui.jam + 1u) % JAM_COUNT);   /* off, duet, trade, bandleader */
        trade_reset();
        pet_seq_band(&seq, 0, 0);
        app_say(ui.jam == JAM_DUET ? "DUET" : ui.jam == JAM_TRADE ? "TRADE" : ui.jam == JAM_BAND ? "BANDLEADER" : "JAMMING",
                ui.jam == JAM_DUET ? HARM_NAME[harmony_kind()] : ui.jam == JAM_TRADE ? "PLAY A PHRASE, THEN LISTEN" :
                ui.jam == JAM_BAND ? "HOLD CHORDS: IT SOLOS" : "OFF");
        break;
    case B_ENV: if (ui.btn >> B_SEL & 1u) start_walk(); else start_feed(); break;       /* SEL + ENV: the Walking Path */
    case B_LFO: if (ui.btn >> B_SEL & 1u) start_sandwich(); else start_bounce(); break; /* SEL + LFO: Chord Sandwiches */
    case B_REC: if (ui.btn >> B_SEL & 1u) start_clock(); else start_hurdles(); break;   /* SEL + REC: the Town Clock */
    case B_ARP: {                        /* ring a friend from town (the others), or say goodbye; SEL: one in another key */
        uint32_t next = ui.visitor;
        if (ui.btn >> B_SEL & 1u) {
            if (pet.stage == STAGE_BABY) { app_say("NOT YET", "A TEEN CAN MEET A FRIEND'S KEY"); break; }
            next = 0;
            do next = 1u + rnd() % ENGINE_COUNT; while (next == pet.engine + 1u || next == ENGINE_THUMP_DRUM + 1u);
            if (ui.visitor) friend_door(0);
            ui.auto_visit = 0;
            ui.pivot_force = 1;
            friend_door(next);
            app_say("DING DONG!", "HUMMING IN ANOTHER KEY");
            break;
        }
        do next = (next + 1u) % (ENGINE_COUNT + 1u); while (next == pet.engine + 1u);
        ui.auto_visit = 0;
        friend_door(next);
        if (next) { app_say("DING DONG!", SPECIES[next - 1u]); ui.chat_at = ui.now + 1500u; song_soon(50); }
        else app_say("SEE YOU", "AROUND TOWN");
        break;
    }
    case B_FX:
        ui.frenzy = (uint8_t)!ui.frenzy;
        habit(H_DJ, 2);
        app_say("FRENZY", ui.frenzy ? "EUCLIDEAN" : "FOUR ON THE FLOOR");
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
        if (ui.btn >> B_SEL & 1u) {      /* SEL + HOME: the trophy room */
            if (rec_dirty) rec_save();
            ui.mode = MODE_TROPHY;
            ui.page = 0;
            ui.cursor = 0;
            seq_update();
            trophy_say();
            break;
        }
        text_cat(t, NOTE_NAME[ui.day_root]);
        text_cat(t, " ");
        text_cat(t, MODE_NAME[ui.day_mode]);
        if (pet.stage != STAGE_ADULT && leaning() != GENRE_NONE) {   /* a baby or teen: who it's growing into */
            char l[28] = "LEANING ";
            text_cat(l, PERSONA[leaning()]);
            app_say(t, l);
        } else app_say("KEY OF THE DAY", t);
        break;
    }
    case B_EDIT:                         /* SEL + EDIT: Fresh Start (a new egg) */
        if (ui.btn >> B_SEL & 1u) {
            uint8_t theme = pet.theme;
            post(EV_ALL_OFF, 0, 0);
            bests_check();
            hof_add();                   /* the pet you had: into the hall of fame */
            rec_save();
            pet_defaults();
            pet.theme = theme;
            pet.session_day = 1;
            ui.mode = MODE_HATCH;
            ui.visitor = 0;
            ui.jam = 0;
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
    uint32_t keys = plat_keys() | obr_keys, btn = plat_buttons() | obr_btn, k, prev;
    int32_t d;
    ui.now = plat_ms();
    obr_tick(ui.now);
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
    for (k = 0; k < NE; k++) {
        d = plat_enc((int)k) + obr_enc[k];
        obr_enc[k] = 0;
        if (d != 0) turned(k, d);
    }
}

void app_input_only(void) { input(); }

/* ------------------------------------------------------------------ lights --- */
static uint32_t lights_lit, lights_dim;   /* the keys as last lit (tests) */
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
    case MODE_FEED: if (!rec.musician) dim = pet_music_key_led_mask(ui.day_root, (PetMode)FOODS[ui.food].mode); break;
    case MODE_DINER: if (!rec.musician) dim = pet_music_key_led_mask(ui.day_root, (PetMode)ui.day_mode) & ~0xFFFu; break;
    case MODE_HOME: {
        uint16_t ch;
        if (rec.musician) break;
        if (ui.ev == EVT_POSTCARD) {     /* a song request: only its mode's keys, the roots bright */
            uint32_t root = 0;
            for (k = 0; k < NKEYS; k++)
                if ((uint32_t)(PET_KEY_LOWEST_NOTE + k) % 12u == ui.day_root) root |= 1u << k;
            dim = pet_music_key_led_mask(ui.day_root, (PetMode)ui.req_mode);
            lit |= dim & root;
        } else if (ui.pivot >= 1u && ui.pivot <= 3u && ui.visitor) {   /* a Pivot Portal: the bridge, chord by chord */
            dim = pet_music_key_led_mask(ui.pivot_key, (PetMode)ui.day_mode);
            lit |= pcs_keys(ui.pivot == 1u ? pivot_common() : ui.pivot == 2u ? pivot_v()
                                               : pet_chord_in_mode(ui.pivot_key, (PetMode)ui.day_mode, 0, 3));
        } else if (pet.sickness >= 25u && cure_ready()) {   /* the Cadence Cure: V's keys, then I's */
            uint16_t v = (uint16_t)(1u << (ui.day_root + 7u) % 12u | 1u << (ui.day_root + 11u) % 12u |
                                    1u << (ui.day_root + 2u) % 12u);   /* a major V, whatever the mode */
            uint16_t i = pet_chord_in_mode(ui.day_root, (PetMode)ui.day_mode, 0, 3);
            dim = pet_music_key_led_mask(ui.day_root, (PetMode)ui.day_mode);
            lit |= pcs_keys(ui.dom_at && ui.now - ui.dom_at < 4000u ? i : v);
        } else if ((ch = song_chord_pcs()) != 0) {   /* Safe Islands bright, Stepping Stones dim */
            uint32_t chk = pcs_keys(ch);
            dim = pcs_keys(stepping_pcs()) & ~chk;
            lit |= chk;
            if (ui.star_at && ui.now - ui.star_at < STAR_MS && !ui.star_hit && pet.stage >= STAGE_TEEN) {
                uint32_t star = pcs_keys((uint16_t)(1u << ui.star_pc));   /* the Target Star blinks */
                if ((ui.now / 90u) & 1u) lit &= ~star;
                else lit |= star;
            }
        } else dim = pet_music_key_led_mask(seq.st_root_pc, (PetMode)seq.st_mode);
        break;
    }
    case MODE_HURDLE: {                  /* the whole bed flashes on the beat */
        int32_t off = (int32_t)(ui.now - ui.beat0), p = (int32_t)ui.period, e = off - ((off + p / 2) / p) * p;
        if (off > -p / 2 && off < (int32_t)HURDLES * p && e > -70 && e < 70) lit |= (1u << NKEYS) - 1u;
        break;
    }
    case MODE_TANTRUM: if ((ui.anim / 4u) & 1u) dim = (1u << NKEYS) - 1u; break;
    case MODE_CLOCK:                     /* the hop toward the firefly bright, the other way dim */
        if (!rec.musician) {
            lit |= pcs_keys((uint16_t)(1u << (ui.clk_cur + (clk_dir() > 0 ? 7u : 5u)) % 12u));
            dim = pcs_keys((uint16_t)(1u << (ui.clk_cur + (clk_dir() > 0 ? 5u : 7u)) % 12u));
        } else if (rec.musician == 2u) dim = pcs_keys((uint16_t)(1u << ui.clk_cur));
        break;
    case MODE_WALK:                      /* the stop's chord bright, the day's scale dim */
        if (!rec.musician) { lit |= pcs_keys(walk_need()); dim = pet_music_key_led_mask(ui.day_root, (PetMode)ui.day_mode); }
        break;
    case MODE_SANDWICH:                  /* the bread bright (root, fifth), the fillings it might want dim */
        if (!rec.musician && ui.sw_round) {
            uint16_t f = 0;
            uint32_t i;
            for (i = 0; i < sw_moods(); i++) f = (uint16_t)(f | 1u << (ui.sw_root + SW_IV[i]) % 12u);
            lit |= pcs_keys((uint16_t)(1u << ui.sw_root | 1u << (ui.sw_root + 7u) % 12u));
            dim = pcs_keys(f);
        }
        break;
    default: break;
    }
    if (s >= 0 && (k = note_key(s)) >= 0 && !rec.musician && ui.mode != MODE_BOUNCE && ui.mode != MODE_HOME)
        lit |= 1u << k;                  /* the note it sings now (not at home: the chords light there; not in Bounce) */
    if (rec.musician == 2u && (ui.mode == MODE_HOME || ui.mode == MODE_FEED || ui.mode == MODE_DINER || ui.mode == MODE_WALK))
        dim |= pcs_keys((uint16_t)(1u << ui.day_root));   /* Musician mode, Soft: only home's keys, dim */
    if (ui.mode == MODE_HATCH) {
        dimb = 1u << B_PLAY;
        b = (ui.now / 500u & 1u) ? 1u << B_PLAY : 0u;
    } else if (ui.mode == MODE_SLEEP) {
        dimb = 1u << B_SAVE;
    } else if (ui.mode == MODE_TROPHY || ui.mode == MODE_SETTINGS || ui.mode == MODE_SOUND) {
        dimb = 1u << B_HOME | (ui.mode != MODE_TROPHY ? 1u << B_GLO : 0u);
        b = 1u << B_HOME | (ui.mode != MODE_TROPHY ? 1u << B_GLO : 0u);
        if (ui.mode == MODE_SOUND && ui.cursor == SND_ROWS - 1u && snd_armed) { dimb |= 1u << B_EDIT; b |= 1u << B_EDIT; }
        if (ui.mode == MODE_SETTINGS && ui.erase_armed) { dimb |= 1u << B_EDIT; b |= 1u << B_EDIT; }
    } else {
        dimb = 1u << B_PLAY | 1u << B_ENV | 1u << B_LFO | 1u << B_REC | 1u << B_ARP | 1u << B_SEQ | 1u << B_FX |
               1u << B_GLO | 1u << B_SAVE | 1u << B_HOME;
        if (ui.mode == MODE_BOUNCE && ui.octave)   /* the keys jumped: the octave button that way glows */
            dimb |= 1u << (ui.octave > 0 ? B_OCTUP : B_OCTDN);
        b = (ui.mode == MODE_BOUNCE && ui.octave ? 1u << (ui.octave > 0 ? B_OCTUP : B_OCTDN) : 0u) |
            (ui.jam ? 1u << B_SEQ : 0u) | (ui.visitor ? 1u << B_ARP : 0u) | (ui.frenzy ? 1u << B_FX : 0u) |
            (ui.mode == MODE_FEED || ui.mode == MODE_DINER ? 1u << B_ENV : 0u) | (ui.mode == MODE_BOUNCE ? 1u << B_LFO : 0u) |
            (ui.mode == MODE_HURDLE ? 1u << B_REC : 0u) | (seq.st_singing ? LED_PLAY_GREEN : 0u) |
            (pet_dirty ? 1u << B_SAVE : 0u);
    }
    lights_lit = lit; lights_dim = dim;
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
    ui.tick_at = plat_ms();
    gremlin_check();
}

void app_frame(void)
{
    static uint32_t last_draw;
    uint32_t m;
    input();
    ann_tick(ui.now);
    clock_step(ui.now - ui.tick_at);
    ui.tick_at = ui.now;
    events_step();
    harmony_step();
    saves_step();
    trade_step();
    band_step();
    walk_step();
    sandwich_step();
    birds_step();
    town_clock_step();
    pet_seq_mute_melody(&seq, ui.ans_n > 0);   /* its answer, not its song's tune */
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
    {                                    /* the duet's minutes */
        static uint32_t duet_ms;
        if (ui.jam == JAM_DUET && ui.mode == MODE_HOME && ui.keys) {
            if ((duet_ms += 16u) >= 1000u) {
                duet_ms = 0;
                rec.duet_s++;
                rec_dirty = 1;
                if (rec.duet_s >= 120u) award(A_DUET);
            }
        }
    }
    if (ui.save_at && (int32_t)(ui.now - ui.save_at) >= 0) {   /* the settings you just made: kept */
        ui.save_at = 0;
        if (pet.hatched && pet_dirty) save_later(1, 0);
        if (rec_dirty) save_later(0, 1);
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

/* ------------------------------------------------------------------ a theme of your own (the companion's files) --- */
static void user_theme_changed(int arrived)   /* a new one is current, or it's gone: the packs found again */
{
    uint32_t before = pet.theme;
    art_init();
    if (arrived && art_user) {           /* it arrives: it's drawn at once */
        pet.theme = (uint8_t)art_user;
        app_say("A NEW THEME!", art_name(art_user));
    } else if (!arrived && before >= art_count()) {
        pet.theme = 1;                   /* (it was drawn in the one that's gone: the Sketchbook) */
        app_say("THEME REMOVED", art_name(pet.theme < art_count() ? 1u : 0u));
    }
    if (pet.theme >= art_count()) pet.theme = art_count() > 1u ? 1u : 0u;
    art_select(pet.theme);
    pet_dirty = 1;
    ui.save_at = ui.now + 3000u;
    ui.redraw = 1;
}
int app_file(uint32_t i, plat_file_info_t *f)
{
    int n;
    if (i > 0u) return -1;
    n = plat_file_size(&USER_THEME);
    f->name = "mytheme.thm";
    f->kind = PLAT_FK_OTHER;
    f->flags = PLAT_FF_READ | PLAT_FF_WRITE | PLAT_FF_DELETE;
    f->size = n < 0 ? 0u : (uint32_t)n;
    f->room = USER_THEME.n - PLAT_FILE_HEAD;
    return 0;
}
int app_file_read(uint32_t i, uint32_t off, uint8_t *dst, uint32_t n) { return i ? -1 : plat_file_read(&USER_THEME, off, dst, n); }
int app_file_begin(uint32_t i, uint32_t size) { return i ? -1 : plat_file_begin(&USER_THEME, size); }
int app_file_write(uint32_t i, uint32_t off, const uint8_t *src, uint32_t n)
{
    return i ? -1 : plat_file_write(&USER_THEME, off, src, n);
}
int app_file_commit(uint32_t i, uint32_t size, uint32_t crc)
{
    int rc = i ? -1 : plat_file_commit(&USER_THEME, size, crc);
    if (rc == 0) user_theme_changed(1);
    return rc;
}
int app_file_delete(uint32_t i)
{
    int rc = i ? -1 : plat_file_delete(&USER_THEME);
    if (rc == 0) user_theme_changed(0);
    return rc;
}
int app_file_busy(void) { return ui.mode >= MODE_FEED && ui.mode <= MODE_TANTRUM; }   /* (not mid-game) */

/* ------------------------------------------------------------------ backup over USB --- */
int app_backup_playing(void) { return 0; }
void app_backup_flush(void) { if (pet.hatched) pet_save(); rec_save(); }   /* a backup starts: as it is now */
void app_backup_hold(int on) { backup_held = (uint8_t)(on != 0); }
void app_backup_restored(void)           /* a pet from a backup: it walks in */
{
    pet_load();
    rec_load();
    post(EV_PLAYER, rec.inst, 0);
    art_select(pet.theme);
    ui.mode = pet.hatched ? MODE_HOME : MODE_HATCH;
    post(EV_SPECIES, pet.engine, pet.preset);
    seq_update();
    ui.redraw = 1;
    app_say("RESTORED", SPECIES[pet.engine]);
}

#include "remote.inc"                    /* the controls over USB, for a computer */

#ifdef PLAT_WEB
int app_lowest_note(void) { return (int)key_note(0); }   /* the plugin's: where the DAW's notes land (plugin/core) */
#endif

#ifdef PLAT_HOST
int app_expect(const char *what, int *got)
{
    if (!strcmp(what, "hatched")) *got = pet.hatched;
    else if (!strcmp(what, "engine")) *got = pet.engine;
    else if (!strcmp(what, "preset")) *got = pet.preset;
    else if (!strcmp(what, "mode")) *got = ui.mode;
    else if (!strcmp(what, "hunger")) *got = pet.hunger;
    else if (!strcmp(what, "happiness")) *got = pet.happiness;
    else if (!strcmp(what, "gremlins")) *got = ui.gremlins;
    else if (!strcmp(what, "singing")) *got = seq.st_singing;
    else if (!strcmp(what, "seq_mode")) *got = seq.st_mode;
    else if (!strcmp(what, "section")) *got = seq.st_section;
    else if (!strcmp(what, "home_mode")) *got = seq.st_home_mode;
    else if (!strcmp(what, "leaning")) *got = leaning();
    else if (!strcmp(what, "habit_velvet")) *got = pet.habit[H_VELVET];
    else if (!strcmp(what, "locked")) *got = seq.st_locked;
    else if (!strcmp(what, "visitor")) *got = ui.visitor;
    else if (!strcmp(what, "day")) *got = pet.session_day;
    else if (!strcmp(what, "stage")) *got = pet.stage;
    else if (!strcmp(what, "persona")) *got = pet.persona;
    else if (!strcmp(what, "souvenirs")) *got = pet.souvenirs;
    else if (!strcmp(what, "bpm")) *got = ui.bpm;
    else if (!strcmp(what, "themes")) *got = (int)art_count();
    else if (!strcmp(what, "user_theme")) *got = (int)art_user;
    else if (!strcmp(what, "awards")) *got = (int)(popcount(rec.awards) + popcount(rec.awards_hi));
    else if (!strncmp(what, "award", 5)) *got = has_award((uint32_t)atoi(what + 5));
    else if (!strcmp(what, "inst")) *got = rec.inst;
    else if (!strcmp(what, "notes")) *got = (int)rec.notes;
    else if (!strcmp(what, "hof")) *got = rec.hof_n;
    else if (!strcmp(what, "pets")) *got = rec.pets;
    else if (!strcmp(what, "page")) *got = ui.page;
    else if (!strcmp(what, "duet")) *got = ui.jam == JAM_DUET;
    else if (!strcmp(what, "jam")) *got = ui.jam;
    else if (!strcmp(what, "walk_step")) *got = ui.mode == MODE_WALK ? ui.walk_step : -1;
    else if (!strcmp(what, "sw_round")) *got = ui.sw_round;
    else if (!strcmp(what, "sw_score")) *got = ui.sw_score;
    else if (!strcmp(what, "birds")) *got = rec.birds;
    else if (!strcmp(what, "clk_round")) *got = ui.mode == MODE_CLOCK ? ui.clk_round : -1;
    else if (!strcmp(what, "clock_seen")) *got = rec.clock_seen;
    else if (!strcmp(what, "pivot")) *got = ui.pivot;
    else if (!strcmp(what, "key_moved")) *got = ui.key_moved;
    else if (!strcmp(what, "pivot_key")) *got = ui.pivot_key;
    else if (!strcmp(what, "key_now")) *got = ui.key_moved ? ui.pivot_key : ui.day_root;
    else if (!strcmp(what, "seq_root")) *got = seq.st_root_pc;
    else if (!strcmp(what, "trades")) *got = (int32_t)ui.trades;
    else if (!strcmp(what, "answering")) *got = ui.ans_n > 0;
    else if (!strcmp(what, "ans_poly_max")) *got = (int32_t)ans_poly_max;
    else if (!strcmp(what, "answers")) *got = (int32_t)answers;
    else if (!strcmp(what, "ring_used")) *got = (int32_t)(kring_w - kring_r);
    else if (!strcmp(what, "load_peak")) *got = (int32_t)load_peak;
    else if (!strcmp(what, "load_level")) *got = (int32_t)load_level;
    else if (!strcmp(what, "cues")) *got = rec.cues;
    else if (!strcmp(what, "calm")) *got = rec.calm;
    else if (!strcmp(what, "big_text")) *got = rec.big_text;
    else if (!strcmp(what, "zoom")) *got = (int32_t)(ui.zoom_until && (int32_t)(ui.now - ui.zoom_until) < 0);
    else if (!strcmp(what, "remote_holding")) *got = obr_holding();
    else if (!strcmp(what, "face")) *got = (int32_t)face_now();
    else if (!strcmp(what, "happiness")) *got = pet.happiness;
    else if (!strcmp(what, "tone")) *got = rec.tone;
    else if (!strcmp(what, "echo_level")) *got = rec.echo;
    else if (!strcmp(what, "preset")) *got = pet.preset;
    else if (!strcmp(what, "save_waiting")) *got = want_pet_save | want_rec_save << 1;
    else if (!strcmp(what, "band")) *got = seq.band_pcs;
    else if (!strcmp(what, "band_chord_pct")) *got = band_notes ? (int32_t)(band_in * 100u / band_notes) : -1;
    else if (!strcmp(what, "band_notes")) *got = (int32_t)band_notes;
    else if (!strcmp(what, "mel_mute")) *got = seq.mel_mute;
    else if (!strcmp(what, "seq_updates")) *got = (int32_t)seq_updates;
    else if (!strcmp(what, "mel_ons")) *got = (int32_t)mel_ons;
    else if (!strcmp(what, "bar")) *got = (int32_t)seq.bar;
    else if (!strcmp(what, "band_energy")) *got = seq.band_energy;
    else if (!strcmp(what, "locked")) *got = seq.quiet_bars;
    else if (!strcmp(what, "cadence")) *got = seq.cadence;
    else if (!strcmp(what, "event")) *got = ui.ev;
    else if (!strcmp(what, "musician")) *got = rec.musician;
    else if (!strcmp(what, "mixhelp")) *got = rec.mixhelp;
    else if (!strcmp(what, "chord")) *got = ui.chord_ok ? (int32_t)(ui.chord_root * 100u + ui.chord_q) : -1;   /* root*100+quality */
    else if (!strcmp(what, "day_root")) *got = ui.day_root;
    else if (!strcmp(what, "day_mode")) *got = ui.day_mode;
    else if (!strcmp(what, "sickness")) *got = pet.sickness;
    else if (!strcmp(what, "safe_islands")) {   /* 1: the song's chord tones are lit, nothing else bright */
        uint16_t ch = song_chord_pcs();
        *got = ch && (lights_lit & ~ui.keys & pcs_keys(ch)) == pcs_keys(ch) ? 1 : 0;
    }
    else if (!strcmp(what, "cure_hint")) {      /* 1: V's keys lit; 2: I's */
        uint16_t v = (uint16_t)(1u << (ui.day_root + 7u) % 12u | 1u << (ui.day_root + 11u) % 12u | 1u << (ui.day_root + 2u) % 12u);
        uint16_t i = pet_chord_in_mode(ui.day_root, (PetMode)ui.day_mode, 0, 3);
        *got = (lights_lit & pcs_keys(v)) == pcs_keys(v) ? 1 : (lights_lit & pcs_keys(i)) == pcs_keys(i) ? 2 : 0;
    }
    else if (!strcmp(what, "snd_edited")) *got = rec.snd_edited;
    else if (!strcmp(what, "snd_slot")) *got = snd_slot;
    else if (!strcmp(what, "mix_edited")) *got = rec.mix_edited;
    else if (!strcmp(what, "snd_decay")) *got = pv_preset_knob(snd_slot / PV_PRESETS, snd_slot % PV_PRESETS, PV_K_DECAY);
    else if (!strcmp(what, "postcard_keys")) {   /* 1: only the request's keys glow, its roots bright */
        uint32_t want = pet_music_key_led_mask(ui.day_root, (PetMode)ui.req_mode), k, ok = lights_dim == want, roots = 0;
        for (k = 0; k < NKEYS; k++) if ((PET_KEY_LOWEST_NOTE + k) % 12u == ui.day_root) roots |= 1u << k;
        *got = ok && roots && (lights_lit & roots) == roots;
    }
    else if (!strcmp(what, "farewells")) *got = ui.farewells;
    else if (!strcmp(what, "talking")) *got = pv_talking(0) | pv_talking(1) << 1;
    else if (!strcmp(what, "sandbox")) *got = rec.sandbox;
    else if (!strcmp(what, "chats")) *got = ui.chats;
    else if (!strcmp(what, "songs")) *got = ui.songs;
    else if (!strcmp(what, "held_you")) *got = (int)pv_held(PV_LANE_PLAYER);
    else if (!strcmp(what, "held_it")) *got = (int)pv_held(PV_LANE_MELODY);
    else if (!strcmp(what, "held_bird")) *got = (int)pv_held(PV_LANE_BIRD);
    else if (!strcmp(what, "voice")) *got = pet.voice;
    else if (!strcmp(what, "look")) *got = pet.fur_look;
    else if (!strcmp(what, "weather")) *got = pet.weather;
    else if (!strcmp(what, "friend_voice")) *got = ui.visitor ? rec.friend_voice[ui.visitor - 1u] : 99;
    else if (!strcmp(what, "friend_look")) *got = ui.visitor ? rec.friend_look[ui.visitor - 1u] : 99;
    else if (!strcmp(what, "pace")) *got = rec.pace;
    else if (!strcmp(what, "armed")) *got = ui.erase_armed != 0u;
    else if (!strcmp(what, "echo")) *got = rec.echo;
    else if (!strcmp(what, "tone")) *got = rec.tone;
    else if (!strcmp(what, "octave")) *got = ui.octave;
    else if (!strcmp(what, "silver")) *got = ui.silver;
    else if (!strcmp(what, "gold")) *got = ui.gold;
    else if (!strcmp(what, "bounce_a")) *got = (int)ui.taps[0];
    else if (!strcmp(what, "bounce_b")) *got = (int)ui.taps[1];
    else if (!strcmp(what, "hour")) *got = (int)hour_now();
    else if (!strcmp(what, "age")) *got = pet.age_h;
    else if (!strcmp(what, "meals_today")) *got = pet.meals_today;
    else if (!strcmp(what, "sung")) *got = sung_note;
    else if (!strcmp(what, "theme")) *got = pet.theme;
    else if (!strcmp(what, "bounce_score")) *got = ui.score;
    else if (!strcmp(what, "bounce_round")) *got = ui.round;
    else if (!strcmp(what, "hurdle_hits")) *got = ui.hits;
    else if (!strncmp(what, "habit", 5)) *got = pet.habit[atoi(what + 5) % 7];
    else return 0;
    return 1;
}
#endif
