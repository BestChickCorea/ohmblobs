/* SPDX-License-Identifier: MPL-2.0 */
/* Synthagotchi: a musical virtual pet for the M-VAVE FM-1, on fm1-base.
 *
 * Part of fm1-base's unity build (device/unity.c, host/plat_host.c), after the platform: gfx.c (cv_*) and
 * announce.c (ann_*) are in scope. The portable parts live in pet/: the Turing / Euclidean sequencer
 * (pet_seq), scales (pet_music) and the creature's voice (pet_voice), compiled at -O2 (fm1.toml o2).
 *
 * Threads: app_render runs in the audio interrupt and owns the sequencer's ISR half and the voice; the main
 * loop (app_frame) owns everything else and talks to the render through the key ring (main -> render) and a few
 * single-writer volatile words (render -> main). */
#include "fastmath.h"
#include "pet_types.h"
#include "pet_music.h"
#include "pet_seq.h"
#include "pet_voice.h"
#include "pet_gfx.h"

#define SR 44117.647f                    /* the FM-1's measured rate (fm1-dev wiki: Audio Output) */

/* ------------------------------------------------------------------ the pet's record (OBJ_PET) --- */
#define PET_MAGIC 0x31544753u            /* "SGT1" */
#define PET_VERSION 1u
typedef struct {                         /* the design doc's PetSaveData, fixed: a real name buffer, enums as bytes;
                                          * storage.c adds the A/B copies and the CRC */
    uint32_t magic;
    uint8_t version, hatched, engine, preset;
    char name[8];
    uint8_t fur, stage, persona, musician;
    uint8_t hunger, happiness, cleanliness, sickness;   /* 0..100 (hunger: 100 = full) */
    uint16_t session_day, rsv0;
    uint32_t play_seconds;
    uint16_t habit[7];                   /* jazz, metal, dj, folk, ambient, chip, velvet points (evolution) */
    uint16_t props_mask;
    uint8_t friends_met, room, octave_plus2, rsv1;
} pet_save_t;
PET_STATIC_ASSERT(sizeof(pet_save_t) <= 64, pet_record_fits_64_bytes);

static pet_save_t pet;
static uint8_t pet_dirty;

/* ------------------------------------------------------------------ species & food --- */
static const char *const SPECIES[ENGINE_COUNT] = {"ALGOR", "BELLOWS", "SPLINE", "THUMP"};
static const char *const SPECIES_KIND[ENGINE_COUNT] = {"FM", "ANALOG", "WAVETABLE", "DRUMS"};
static const char *const SPECIES_LINE[ENGINE_COUNT] = {"A THEATRICAL PERFECTIONIST", "A WARM-HEARTED DAYDREAMER",
                                                       "A JITTERY LITTLE TINKERER", "NO INDOOR VOICE AT ALL"};
static const char *const MODE_ABBR[PET_MODE_COUNT] = {"ION", "DOR", "PHR", "LYD", "MIX", "AEO", "LOC",
                                                      "MAJ", "MIN", "BLU", "WT"};
static const char *const MODE_NAME[PET_MODE_COUNT] = {"IONIAN", "DORIAN", "PHRYGIAN", "LYDIAN", "MIXOLYDIAN",
                                                      "AEOLIAN", "LOCRIAN", "MAJOR PENT", "MINOR PENT", "BLUES",
                                                      "WHOLE TONE"};
static const char *const ROOM_NAME[8] = {"CEDAR CABIN", "LATE-NIGHT DINER", "MIDNIGHT PINES", "REC ROOM",
                                         "STREET CORNER", "RIDGE OVERLOOK", "CORNER BODEGA", "VELVET STAGE"};
static const char *const NOTE_NAME[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
static const char *const PERSONA[GENRE_COUNT] = {"BABY", "JAZZ CAT", "BLACK METAL", "CLUB DJ", "JUNKYARD FOLK",
                                                 "SPACE CADET", "CHIPTUNE", "VELVET CROONER"};
/* Modal Cooking: what each mode tastes like */
typedef struct { uint8_t mode; const char *taste, *dish; } food_t;
static const food_t FOODS[4] = {{PET_MODE_LYDIAN, "SWEET", "LYDIAN PIE"},
                                {PET_MODE_DORIAN, "SAVORY", "DORIAN STEW"},
                                {PET_MODE_PHRYGIAN, "SPICY", "PHRYGIAN CHILI"},
                                {PET_MODE_LOCRIAN, "SOUR", "LOCRIAN PICKLES"}};

/* ------------------------------------------------------------------ main -> render: the key ring --- */
enum { EV_ON, EV_OFF, EV_DRUM, EV_SPECIES, EV_ALL_OFF };
#define RING 64u
static volatile uint32_t kring[RING];
static volatile uint32_t kring_w, kring_r;
static void post(uint32_t type, uint32_t a, uint32_t b)
{
    uint32_t w = kring_w;
    if (w - kring_r >= RING) return;      /* full: drop (a key mashed in a stalled frame) */
    kring[w % RING] = type | a << 8 | b << 16;
    kring_w = w + 1u;
}

/* ------------------------------------------------------------------ render --- */
static PetSeq seq;
static volatile int32_t sung_note = -1;  /* the melody note the pet sings now (for the key lights) */
static volatile uint32_t sung_at;        /* render blocks: when it started */
static volatile uint32_t blocks;
static volatile uint8_t visitor_melodic; /* a melodic friend visits: it sings a third above */
static float gain_now;
static float buf_l[256], buf_r[256];

static uint8_t scale_up(uint8_t note, uint32_t steps)   /* the note `steps` scale degrees up, in today's mode */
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
            sung_at = blocks;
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
    while (kring_r != kring_w) {           /* the player's keys and the UI's cues */
        uint32_t m = kring[kring_r % RING], a = (m >> 8) & 0xFFu, b = m >> 16;
        kring_r = kring_r + 1u;
        switch (m & 0xFFu) {
        case EV_ON: pv_note_on(PV_LANE_PLAYER, a, b); break;
        case EV_OFF: pv_note_off(PV_LANE_PLAYER, a); break;
        case EV_DRUM: pv_drum(a, b); break;
        case EV_SPECIES: pv_all_off(); pv_species(a, b); break;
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
    blocks = blocks + 1u;
}

void app_panic(void) { post(EV_ALL_OFF, 0, 0); }

/* ------------------------------------------------------------------ UI state --- */
enum { MODE_HATCH, MODE_HOME, MODE_FEED };
static struct {
    uint8_t mode, redraw;
    char msg[2][28];
    uint32_t msg_until;
    uint32_t keys, btn;
    uint32_t rng;
    /* the day */
    uint8_t day_root, day_mode;
    /* the knobs */
    uint16_t bpm;
    uint8_t chaos, duet, frenzy, visitor;          /* visitor: 0 none, else SynthEngineType + 1 */
    uint8_t persona_preview;                       /* K4: hear an adult persona before it evolves */
    int8_t octave;
    /* hatching */
    uint8_t egg, egg_preset;
    /* care */
    uint8_t food, fed_notes, fed_good, fed_chord;  /* Modal Cooking in progress */
    uint8_t gremlins, gremlin_note[4];
    int32_t sweep;                                 /* K2 turned clockwise since the last pop */
    uint32_t tick_at, sleep_until;
    /* the creature's body */
    float squash, stretch, inflate, look_x, look_y, door;
    uint32_t last_kicks, last_snares, blink_at, spikes_until;
    uint32_t anim;
    uint32_t last_turn;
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

static uint8_t stat_add(uint8_t v, int32_t d) { return (uint8_t)clamp((int32_t)v + d, 0, 100); }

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
    c.chaos = ui.chaos;
    c.turing_len = 8;
    c.run_mode = (ui.duet || ui.visitor) && ui.mode == MODE_HOME ? PET_RUN_CONTINUOUS : PET_RUN_IDLE;
    c.resident = pet.engine;
    c.thump_present = pet.engine == ENGINE_THUMP_DRUM || ui.visitor == ENGINE_THUMP_DRUM + 1u;
    c.frenzy = ui.frenzy;
    c.folk_six_eight = (uint8_t)(pet.session_day & 1u);
    c.idle_min_s = 30;                   /* prototype: half a minute to a minute and a half of quiet (the design: a few minutes) */
    c.idle_max_s = 90;
    pet_seq_apply(&seq, &c);
    visitor_melodic = ui.visitor && ui.visitor != ENGINE_THUMP_DRUM + 1u;
}

/* ------------------------------------------------------------------ the pet's life --- */
static void new_day(void)                /* each cold boot: a new Key & Mode of the Day */
{
    uint32_t h = (uint32_t)pet.session_day * 2654435761u ^ 0x5bd1e995u;
    h ^= h >> 15;
    ui.day_root = (uint8_t)(h % 12u);
    ui.day_mode = (uint8_t)((h >> 8) % 7u);  /* the seven diatonic modes */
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
    if (plat_store_load(OBJ_PET, &pet, sizeof pet) != (int)sizeof pet || pet.magic != PET_MAGIC ||
        pet.engine >= ENGINE_COUNT || pet.preset >= PV_PRESETS || pet.persona >= GENRE_COUNT)
        pet_defaults();
}

static int pet_save(void)                /* "Tuck In" and the milestones: the main loop only */
{
    int r = plat_store_save(OBJ_PET, &pet, sizeof pet);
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
    pv_species(pet.engine, pet.preset);
    pet_seq_init(&seq, ui.rng);
    seq_update();
}

/* ------------------------------------------------------------------ care --- */
static void start_feed(void)
{
    ui.food = (uint8_t)(rnd() % 4u);
    ui.fed_notes = ui.fed_good = ui.fed_chord = 0;
    ui.mode = MODE_FEED;
    pet_seq_user_activity(&seq);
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
        if (rel == 0u || rel == 7u || rel == pet_scales[m].semis[2]) ui.fed_chord++;   /* root, 3rd, 5th: tonal gravity */
    }
    if (ui.fed_notes >= 8u) {            /* a phrase of eight: a meal */
        int32_t score = ui.fed_good * 100 / 8, chord = ui.fed_chord;
        char t[28] = "";
        pet.hunger = stat_add(pet.hunger, score * 35 / 100 + chord);
        pet.happiness = stat_add(pet.happiness, score / 12 + (pet.musician ? 5 : 0));
        if (m == PET_MODE_PHRYGIAN || m == PET_MODE_LOCRIAN) pet.sickness = stat_add(pet.sickness, 4);
        pet.habit[m == PET_MODE_DORIAN ? 0 : m == PET_MODE_LYDIAN ? 3 : 1] += (uint16_t)(score / 10);
        ui.mode = MODE_HOME;
        seq_update();
        pet_dirty = 1;
        pet_save();                      /* a milestone: a craving met */
        int_text(score, t);
        text_cat(t, "% IN TASTE");
        app_say(score >= 75 ? "YUM!" : score >= 40 ? "NOT BAD" : "BLEH...", t);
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

static void life_tick(void)              /* every 20 s awake: the prototype's day runs fast */
{
    pet.play_seconds += 20u;
    pet.hunger = stat_add(pet.hunger, -2);
    pet.cleanliness = stat_add(pet.cleanliness, -2);
    if (pet.hunger < 30u || pet.cleanliness < 30u) pet.happiness = stat_add(pet.happiness, -2);
    if (pet.hunger < 20u || pet.cleanliness < 25u) pet.sickness = stat_add(pet.sickness, 2);
    else if (pet.hunger > 60u && pet.cleanliness > 60u) pet.sickness = stat_add(pet.sickness, -1);
    if (pet.stage == STAGE_BABY && pet.play_seconds >= 20u * 60u) {   /* 20 minutes awake: a teen */
        pet.stage = STAGE_TEEN;
        pet_save();
        app_say("GROWING UP!", "NOW A TEEN");
    }
    gremlin_check();
    seq_update();
    pet_dirty = 1;
    ui.redraw = 1;
}

static void hatch(void)
{
    pet_defaults();
    pet.hatched = 1;
    pet.engine = ui.egg;
    pet.preset = ui.egg_preset;
    pet.fur = (uint8_t)(ui.egg * PV_PRESETS + ui.egg_preset);
    pet.stage = STAGE_BABY;
    pet.session_day = 1;
    for (uint32_t i = 0; i < 7u && SPECIES[ui.egg][i]; i++) pet.name[i] = SPECIES[ui.egg][i];
    ui.mode = MODE_HOME;
    post(EV_SPECIES, pet.engine, pet.preset);
    pet_save();
    seq_update();
    pet_seq_inspire_now(&seq);           /* its first song */
    app_say("IT HATCHED!", SPECIES_LINE[pet.engine]);
}

/* ------------------------------------------------------------------ input --- */
static void key_down(uint32_t k)
{
    int32_t note = PET_KEY_LOWEST_NOTE + (int32_t)k + 12 * ui.octave;
    note = clamp(note, 0, 127);
    post(EV_ON, (uint32_t)note, 100u);
    pet_seq_user_activity(&seq);         /* the accompaniment lock: its melody holds still under yours */
    ui.look_x = ((float)k - 13.0f) / 13.0f;   /* it looks at the key you play */
    ui.look_y = 0.6f;
    if (ui.mode == MODE_FEED) {
        feed_note((uint32_t)note);
    } else if (ui.mode == MODE_HOME) {
        uint32_t g;
        for (g = 0; g < ui.gremlins; g++)    /* the gremlin's drone, matched by ear (unison or octave): pop */
            if ((uint32_t)note % 12u == ui.gremlin_note[g]) {
                ui.gremlin_note[g] = ui.gremlin_note[ui.gremlins - 1u];
                pop_gremlin("MATCHED BY EAR");
                break;
            }
        if (pet_music_note_in_mode((uint8_t)note, ui.day_root, (PetMode)ui.day_mode) && (rnd() & 7u) == 0u)
            pet.happiness = stat_add(pet.happiness, 1);
    }
}

static void turned(uint32_t enc, int32_t d)
{
    char t[24];
    ui.last_turn = plat_ms();
    ui.look_x = d > 0 ? 0.8f : -0.8f;
    ui.look_y = -0.3f;
    if (pet.engine == ENGINE_SPLINE_WT) ui.stretch = 0.25f;   /* Spline stretches when startled */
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
    switch (enc) {
    case EN_SELECT:                      /* the town: visit its rooms */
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
        int_text(ui.chaos * 100 / 255, t);
        text_cat(t, "%");
        app_say("MUTATION", t);
        break;
    case EN_K2:                          /* the high-pass sweep: Bellows inflates, gremlins pop */
        ui.inflate = fm_clampf(ui.inflate + (float)d * 0.04f, -0.25f, 0.3f);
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
    case EN_K4:                          /* preview: the adult personas' music */
        ui.persona_preview = (uint8_t)((ui.persona_preview + GENRE_COUNT + (d > 0 ? 1u : GENRE_COUNT - 1u)) % GENRE_COUNT);
        app_say("PERSONA", PERSONA[ui.persona_preview]);
        break;
    default: break;
    }
    seq_update();
}

static void pressed(uint32_t b)
{
    if (ui.mode == MODE_HATCH) {
        if (b == B_PLAY || b == B_SAVE) hatch();
        return;
    }
    ui.sleep_until = 0;
    switch (b) {
    case B_PLAY:
        pet_seq_inspire_now(&seq);
        app_say("SING!", "A STRIKE OF INSPIRATION");
        break;
    case B_SEQ:
        ui.duet = (uint8_t)!ui.duet;
        app_say("DUET", ui.duet ? "ON: IT SINGS ALONG" : "OFF");
        break;
    case B_ENV:
        if (ui.mode == MODE_FEED) { ui.mode = MODE_HOME; app_say("NOT HUNGRY", ""); }
        else start_feed();
        break;
    case B_ARP: {                        /* ring a friend from town (the others), or say goodbye */
        uint32_t next = ui.visitor;
        do next = (next + 1u) % (ENGINE_COUNT + 1u); while (next == pet.engine + 1u);
        ui.visitor = (uint8_t)next;
        ui.door = 1.0f;
        if (next) {
            pet.friends_met |= (uint8_t)(1u << (next - 1u));
            pet_dirty = 1;
            if (next == ENGINE_THUMP_DRUM + 1u) { post(EV_DRUM, 38u, 110u); post(EV_DRUM, 37u, 90u); }
            else { post(EV_ON, 76u, 70u); post(EV_ON, 83u, 60u); post(EV_OFF, 76u, 0); post(EV_OFF, 83u, 0); }
            app_say("DING DONG!", SPECIES[next - 1u]);
        } else {
            app_say("SEE YOU", "AROUND TOWN");
        }
        break;
    }
    case B_FX:
        ui.frenzy = (uint8_t)!ui.frenzy;
        app_say("FRENZY", ui.frenzy ? "EUCLIDEAN" : "FOUR ON THE FLOOR");
        break;
    case B_GLO:
        pet.musician = (uint8_t)!pet.musician;
        pet_dirty = 1;
        app_say("MUSICIAN MODE", pet.musician ? "ON: NO HINTS" : "OFF: KEYS LIT");
        break;
    case B_SAVE:                         /* Tuck In: saved, and the screen dims until you play */
        if (pet_save() == 0) {
            ui.sleep_until = 1u;
            app_say("TUCKED IN", "SWEET DREAMS");
        } else {
            app_say("SAVE", "FAILED");
        }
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
            app_say(SPECIES[pet.engine], PERSONA[pet.stage == STAGE_ADULT ? pet.persona : ui.persona_preview]);
        }
        break;
    default: break;
    }
    seq_update();
}

static void input(void)
{
    uint32_t keys = plat_keys(), btn = plat_buttons(), k;
    int32_t d;
    for (k = 0; k < NKEYS; k++) {
        uint32_t bit = 1u << k;
        if ((keys & bit) && !(ui.keys & bit)) {
            ui.sleep_until = 0;
            key_down(k);
        } else if (!(keys & bit) && (ui.keys & bit)) {
            int32_t note = clamp(PET_KEY_LOWEST_NOTE + (int32_t)k + 12 * ui.octave, 0, 127);
            post(EV_OFF, (uint32_t)note, 0);
        }
    }
    {
        uint32_t prev = ui.btn;
        ui.btn = btn;                    /* (pressed reads SEL held from it) */
        for (k = 0; k < NB; k++)
            if ((btn >> k & 1u) && !(prev >> k & 1u)) pressed(k);
        if (btn != prev) ui.redraw = 1;
    }
    for (k = 0; k < NE; k++)
        if ((d = plat_enc((int)k)) != 0) turned(k, d);
    if (keys != ui.keys) ui.redraw = 1;
    ui.keys = keys;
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
    if (ui.mode == MODE_FEED)
        dim = pet.musician ? 0u : pet_music_key_led_mask(ui.day_root, (PetMode)FOODS[ui.food].mode);
    else if (ui.mode == MODE_HOME && !pet.musician)
        dim = pet_music_key_led_mask(seq.st_root_pc, (PetMode)seq.st_mode);
    if (s >= 0 && (k = note_key(s)) >= 0 && !pet.musician) lit |= 1u << k;   /* the note it sings now */
    if (ui.mode == MODE_HATCH) { dimb = 1u << B_PLAY; b = (plat_ms() / 500u & 1u) ? 1u << B_PLAY : 0u; }
    else {
        dimb = 1u << B_PLAY | 1u << B_ENV | 1u << B_ARP | 1u << B_SEQ | 1u << B_FX | 1u << B_GLO | 1u << B_SAVE | 1u << B_HOME;
        b = (ui.duet ? 1u << B_SEQ : 0u) | (ui.visitor ? 1u << B_ARP : 0u) | (ui.frenzy ? 1u << B_FX : 0u) |
            (ui.mode == MODE_FEED ? 1u << B_ENV : 0u) | (seq.st_singing ? LED_PLAY_GREEN : 0u) |
            (pet_dirty ? 1u << B_SAVE : 0u) | (pet.musician ? 1u << B_GLO : 0u);
    }
    plat_lights(b, lit, dimb, dim, 1);
}

/* ------------------------------------------------------------------ drawing --- */
#include "pet_draw.h"

void app_ui_init(void)
{
    lcd_fill(0, 0, 240, 240, C_BLACK);
    ui.redraw = 1;
    ui.tick_at = plat_ms() + 20000u;
    gremlin_check();
}

void app_frame(void)
{
    static uint32_t last_draw, last_insp;
    uint32_t now = plat_ms();
    input();
    ann_tick(now);
    if (ui.mode != MODE_HATCH && (int32_t)(now - ui.tick_at) >= 0) {
        ui.tick_at = now + 20000u;
        life_tick();
    }
    if (seq.st_inspirations != last_insp) {   /* a Strike of Inspiration: the lightbulb */
        last_insp = seq.st_inspirations;
        ui.redraw = 1;
    }
    body_step(now);
    lights();
    plat_backlight(ui.sleep_until ? PLAT_BACKLIGHT_MIN : PLAT_BACKLIGHT_FULL);   /* dims without the keys going dark */
    if (ui.msg_until && now >= ui.msg_until) { ui.msg_until = 0; ui.redraw = 1; }
    if (now - last_draw >= 40u) {        /* ~25 frames a second: the creature always moves a little */
        last_draw = now;
        draw();
        ui.redraw = 0;
    }
}

#ifdef PLAT_HOST
int app_expect(const char *what, int *got)
{
    if (!strcmp(what, "hatched")) *got = pet.hatched;
    else if (!strcmp(what, "engine")) *got = pet.engine;
    else if (!strcmp(what, "preset")) *got = pet.preset;
    else if (!strcmp(what, "mode")) *got = ui.mode;
    else if (!strcmp(what, "hunger")) *got = pet.hunger;
    else if (!strcmp(what, "sickness")) *got = pet.sickness;
    else if (!strcmp(what, "gremlins")) *got = ui.gremlins;
    else if (!strcmp(what, "singing")) *got = seq.st_singing;
    else if (!strcmp(what, "locked")) *got = seq.st_locked;
    else if (!strcmp(what, "visitor")) *got = ui.visitor;
    else if (!strcmp(what, "day")) *got = pet.session_day;
    else return 0;
    return 1;
}
#endif
