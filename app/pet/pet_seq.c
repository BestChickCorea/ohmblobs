/*
 * pet_seq.c - Genre-morphing Turing Machine + Euclidean sequencer.
 * See pet_seq.h for the threading contract.
 */
#include "pet_seq.h"
#include "pet_config.h"
/* (no <string.h>: the FM-1 build has no C library headers; these two are all it needs) */
static void pet_zero(void *d, uint32_t n) { uint8_t *p = (uint8_t *)d; while (n--) *p++ = 0; }
static void pet_copy(void *d, const void *s, uint32_t n)
{
    uint8_t *p = (uint8_t *)d;
    const uint8_t *q = (const uint8_t *)s;
    while (n--) *p++ = *q++;
}
/* the audio interrupt's own copies (RAM code can't call the ones above, in the flash) */
PET_INLINE void pet_zero_r(void *d, uint32_t n) { uint8_t *p = (uint8_t *)d; while (n--) *p++ = 0; }
PET_INLINE void pet_copy_r(void *d, const void *s, uint32_t n)
{
    uint8_t *p = (uint8_t *)d;
    const uint8_t *q = (const uint8_t *)s;
    while (n--) *p++ = *q++;
}
PET_INLINE uint8_t deg_to_note_r(const PetScale *sc, uint8_t root_midi, int16_t degree)   /* pet_music_degree_to_note */
{
    int16_t oct = 0, n = (int16_t)sc->count, note;
    if (n == 0) return root_midi;
    if (degree > 64) degree = 64;
    if (degree < -64) degree = -64;
    while (degree < 0) { degree = (int16_t)(degree + n); oct--; }
    while (degree >= n) { degree = (int16_t)(degree - n); oct++; }
    note = (int16_t)(root_midi + oct * 12 + sc->semis[degree]);
    if (note < 0) note = 0;
    if (note > 127) note = 127;
    return (uint8_t)note;
}

#define LOCK_HOLD_BARS  2u   /* accompaniment lock lasts 2 bars after the
                                player's last note                       */

/* ====================================================================== */
/* Genre table (flash; read only by pet_seq_apply in the main loop)       */
/* ====================================================================== */
typedef enum {
    DS_NONE = 0, DS_FOUR_FLOOR, DS_SWING_RIDE, DS_WALTZ, DS_SIX_EIGHT,
    DS_BLAST, DS_CHUG, DS_CHIP, DS_TWELVE_EIGHT
} DrumStyle;

typedef struct {
    uint32_t flags;
    uint8_t  mode, mode_alt, alt_every;
    uint8_t  root_pc;        /* 0xFF = Key of the Day                    */
    uint8_t  base_oct;
    uint8_t  span, density;
    uint8_t  step, swing, beat, beats, note_len;
    uint8_t  chord_tones;
    int8_t   prog[4];
    uint8_t  prog_bars, chaos_floor;
    uint8_t  drum_style, drum_step, drum_swing;
} GenreDef;

/* Song forms. {letter, bars, shift (scale degrees), flags} */
#define S(l, b, sh, f) { l, b, sh, f }
typedef struct { uint8_t len, solo; PetSection s[PET_SEQ_FORM_MAX]; } FormDef;
enum { FORM_BABY, FORM_TEEN, FORM_JAZZ, FORM_METAL, FORM_DJ, FORM_FOLK, FORM_AMBIENT, FORM_CHIP,
       FORM_CROONER, FORM_GRUNGE, FORM_COUNT };
static const FormDef k_forms[FORM_COUNT] = {
    /* a baby: a little tune and its echo */
    [FORM_BABY]   = { 2, 0, { S(0,2,0,0), S(0,2,0,SEC_VARY) } },
    /* a teen: AABA, a bridge up a fourth */
    [FORM_TEEN]   = { 4, 0, { S(0,2,0,0), S(0,2,0,SEC_VARY), S(1,2,3,0), S(0,2,0,0) } },
    /* jazz: the head (AABA), then, when it plays on, a solo chorus over the same changes */
    [FORM_JAZZ]   = { 4, 1, { S(0,2,0,0), S(0,2,0,SEC_VARY), S(1,2,3,SEC_DENSE), S(0,2,0,0) } },
    /* black metal: riff, riff, a second riff a half step up (bII), again, the first riff */
    [FORM_METAL]  = { 5, 0, { S(0,2,0,0), S(0,2,0,SEC_VARY), S(1,2,1,SEC_DENSE), S(1,2,1,SEC_DENSE),
                              S(0,2,0,0) } },
    /* club: the beat alone, a build, the drop, a breakdown with no drums, the drop again */
    [FORM_DJ]     = { 5, 0, { S(0,1,0,SEC_DRUMS_ONLY), S(0,2,0,SEC_SPARSE), S(0,2,0,SEC_DENSE),
                              S(1,2,3,SEC_NO_DRUMS | SEC_SPARSE), S(0,2,0,SEC_DENSE) } },
    /* folk: verse, chorus (up a third, fuller), verse, chorus */
    [FORM_FOLK]   = { 4, 0, { S(0,2,0,SEC_SPARSE), S(1,2,2,SEC_DENSE), S(0,2,0,SEC_SPARSE | SEC_VARY),
                              S(1,2,2,SEC_DENSE) } },
    /* ambient: long drifting panels, a fourth up in the middle, back home */
    [FORM_AMBIENT]= { 3, 0, { S(0,4,0,0), S(1,4,3,SEC_SPARSE), S(0,4,0,SEC_VARY) } },
    /* chiptune: a game loop. A A, a B on the fifth, A, then B again before it loops */
    [FORM_CHIP]   = { 4, 0, { S(0,2,0,0), S(0,2,0,0), S(1,2,4,SEC_DENSE), S(0,2,0,SEC_VARY) } },
    /* the crooner: AABA, sparse verses, the bridge swells up a fourth */
    [FORM_CROONER]= { 4, 0, { S(0,2,0,SEC_SPARSE), S(0,2,0,SEC_SPARSE | SEC_VARY), S(1,2,3,0),
                              S(0,2,0,SEC_SPARSE) } },
    /* grunge and thrash: verse quiet, chorus loud, verse, chorus */
    [FORM_GRUNGE] = { 4, 0, { S(0,2,0,SEC_SPARSE), S(1,2,3,SEC_DENSE), S(0,2,0,SEC_SPARSE | SEC_VARY),
                              S(1,2,3,SEC_DENSE) } },
};
#undef S

#define DAY PET_MODE_DAY
static const GenreDef k_genres[GENRE_COUNT] = {
    /* Default / Baby: cheerful diatonic 8ths in the Key of the Day */
    [GENRE_NONE] = { PSF_DIATONIC,
        DAY, DAY, 0, 0xFF, 4, 8, 170, 12, 0, 24, 4, 10, 0,
        { 0, 3, 4, 0 }, 0, 0, DS_FOUR_FLOOR, 6, 0 },
    /* Jazz Cat: swung 8ths, rootless 9th chords on i7-IV7 Dorian vamp,
     * whole-tone runs, minor-2nd clusters */
    [GENRE_JAZZ_CAT] = { PSF_DIATONIC | PSF_CHORDS | PSF_WT_RUNS | PSF_M2_CLUSTER,
        PET_MODE_DORIAN, DAY, 0, 0xFF, 4, 9, 150, 12, 4, 24, 4, 9, 5,
        { 0, 3, 0, 3 }, 1, 0, DS_SWING_RIDE, 12, 4 },
    /* Black Metal Overlord: 32nd tremolo picking, Phrygian with a
     * Locrian bar every 4, i-bII-i-v(dim, tritone), blast beats */
    [GENRE_BLACK_METAL] = { PSF_TREMOLO | PSF_SUB_OCT | PSF_WIND,
        PET_MODE_PHRYGIAN, PET_MODE_LOCRIAN, 4, 0xFF, 3, 7, 200, 3, 0, 24, 4, 2, 3,
        { 0, 1, 0, 4 }, 1, 0, DS_BLAST, 6, 0 },
    /* Club DJ: octave 16th bass, sidechain pump, formant vowel stabs */
    [GENRE_CLUB_DJ] = { PSF_DIATONIC | PSF_OCT_BASS | PSF_SIDECHAIN | PSF_FORMANT,
        DAY, DAY, 0, 0xFF, 4, 5, 90, 6, 0, 24, 4, 4, 0,
        { 0, 0, 5, 3 }, 2, 0, DS_FOUR_FLOOR, 6, 0 },
    /* Junkyard Folk: lopsided 3/4 (or 6/8) parlor waltz, harmonica 5ths */
    [GENRE_JUNKYARD_FOLK] = { PSF_DIATONIC | PSF_FIFTHS,
        DAY, DAY, 0, 0xFF, 4, 8, 160, 12, 2, 24, 3, 10, 0,
        { 0, 3, 4, 0 }, 1, 0, DS_WALTZ, 12, 2 },
    /* Ambient Space Cadet: coprime 7/11/13 tape loops + slow swells */
    [GENRE_AMBIENT_SPACE] = { PSF_POLY_LOOPS | PSF_SWELLS,
        DAY, DAY, 0, 0xFF, 4, 10, 255, 12, 0, 24, 4, 20, 3,
        { 0, 4, 5, 3 }, 4, 10, DS_NONE, 6, 0 },
    /* Chiptune Gremlin: 16th arps, 12.5/25 % duty sweeps, noise snares */
    [GENRE_CHIPTUNE] = { PSF_ARP16 | PSF_DUTY_SWEEP,
        DAY, DAY, 0, 0xFF, 5, 7, 220, 6, 0, 24, 4, 5, 0,
        { 0, 5, 3, 4 }, 1, 0, DS_CHIP, 6, 0 },
    /* Velvet Lounge Crooner: 12/8, tremolo bell maj7 arps over
     * F#m -> Dmaj7 (i -> VI in F# Aeolian) swells, sparse crooning */
    [GENRE_VELVET_CROONER] = { PSF_TREM_BELL | PSF_SWELLS,
        PET_MODE_AEOLIAN, DAY, 0, 6, 4, 7, 70, 12, 0, 36, 4, 10, 4,
        { 0, 5, 0, 5 }, 2, 0, DS_TWELVE_EIGHT, 12, 0 },
};
#undef DAY

/* ====================================================================== */
/* Helpers                                                                */
/* ====================================================================== */
PET_INLINE uint32_t xorshift32_r(uint32_t *s)
{
    uint32_t x = *s;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    *s = x;
    return x;
}
static uint32_t xorshift32(uint32_t *s)
{
    uint32_t x = *s;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    *s = x;
    return x;
}

uint32_t pet_euclid(uint8_t k, uint8_t n, uint8_t rot)
{
    uint32_t mask = 0;
    uint8_t  acc, i, pos;

    if (n == 0 || n > 32 || k == 0) return 0;
    if (k > n) k = n;
    while (rot >= n) rot = (uint8_t)(rot - n);
    acc = (uint8_t)(n - k);           /* makes step 0 a hit */
    for (i = 0; i < n; i++) {
        acc = (uint8_t)(acc + k);
        if (acc >= n) {
            acc = (uint8_t)(acc - n);
            pos = (uint8_t)(i + rot);
            if (pos >= n) pos = (uint8_t)(pos - n);
            mask |= 1ul << pos;
        }
    }
    return mask;
}

static void build_drums(PetSeqProfile *p, uint8_t style,
                        const PetSeqControl *c, uint32_t *rng, uint16_t ppb)
{
    static const uint8_t std_notes[4] = { PET_DRUM_KICK, PET_DRUM_SNARE,
                                          PET_DRUM_HAT,  PET_DRUM_OHAT };
    uint32_t *m = p->drum_mask;
    uint8_t n;

    pet_copy(p->drum_note, std_notes, sizeof std_notes);
    p->drum_vel[0] = 110; p->drum_vel[1] = 100;
    p->drum_vel[2] = 70;  p->drum_vel[3] = 80;
    pet_zero(m, sizeof p->drum_mask);

    /* Frenzy: Euclidean on 16ths (unless the Overlord's blast wins) */
    if (c->frenzy && style != DS_BLAST && style != DS_NONE && (ppb % 6u) == 0) {
        uint32_t r = xorshift32(rng);
        p->drum_step = 6; p->drum_swing = 0;
        n = (uint8_t)(ppb / 6u);
        if (n > 32) n = 32;
        p->drum_steps = n;
        m[0] = pet_euclid((uint8_t)(3u + r % 3u), n, 0);
        m[1] = pet_euclid((uint8_t)(2u + ((r >> 3) & 1u)), n, (uint8_t)(n / 4u));
        m[2] = pet_euclid((uint8_t)((n * 3u) / 4u - ((r >> 5) & 1u)), n, 1);
        m[3] = pet_euclid((uint8_t)(1u + ((r >> 7) & 1u)), n, (uint8_t)(n / 2u + 1u));
    } else {
        p->drum_steps = (p->drum_step && ppb / p->drum_step <= 32u)
                      ? (uint8_t)(ppb / p->drum_step) : 0;
        switch (style) {
        case DS_FOUR_FLOOR:
            m[0] = 0x1111; m[1] = 0x1010; m[2] = 0x4444; break;
        case DS_SWING_RIDE:   /* 8 swung 8ths: feathered kick, ride, pedal hat */
            m[0] = 0x55; m[2] = 0xDD; m[3] = 0x44;
            p->drum_note[2] = PET_DRUM_RIDE; p->drum_note[3] = PET_DRUM_HAT;
            p->drum_vel[0] = 45; p->drum_vel[2] = 75; p->drum_vel[3] = 60;
            break;
        case DS_WALTZ:        /* 3/4 in 8ths: oom-pah-pah */
            m[0] = 0x01; m[1] = 0x14;
            p->drum_note[1] = PET_DRUM_RIM; p->drum_vel[1] = 80; break;
        case DS_SIX_EIGHT:
            m[0] = 0x01; m[1] = 0x08; m[2] = 0x3F;
            p->drum_note[1] = PET_DRUM_RIM; p->drum_vel[2] = 50; break;
        case DS_BLAST:        /* double-kick blast */
            m[0] = 0xFFFF; m[1] = 0xAAAA; m[3] = 0x1111;
            p->drum_vel[0] = 100; break;
        case DS_CHUG:         /* gallop kick under palm mutes */
            m[0] = 0x3333; m[1] = 0x1010; m[3] = 0x0101; break;
        case DS_CHIP:
            m[0] = 0x0101; m[1] = 0x1010; m[2] = 0x5555;
            p->drum_note[1] = PET_DRUM_NOISE; p->drum_vel[2] = 50; break;
        case DS_TWELVE_EIGHT: /* 12 8ths: brushed shuffle */
            m[0] = 0x041; m[1] = 0x208; m[2] = 0xFFF;
            p->drum_vel[1] = 70; p->drum_vel[2] = 45; break;
        default: break;
        }
    }

    n = p->drum_steps;
    if (!c->thump_present || n == 0) {
        pet_zero(m, sizeof p->drum_mask);
    } else if (n < 32) {
        uint8_t i;
        for (i = 0; i < PET_SEQ_DRUM_LANES; i++) m[i] &= (1ul << n) - 1u;
    }
}

void pet_seq_control_defaults(PetSeqControl *c)
{
    pet_zero(c, sizeof *c);
    c->bpm         = 96;
    c->day_root_pc = 0;
    c->day_mode    = PET_MODE_IONIAN;
    c->genre       = GENRE_NONE;
    c->chaos       = 48;
    c->turing_len  = 8;
    c->run_mode    = PET_RUN_IDLE;
    c->resident    = ENGINE_ALGOR_FM;
    c->idle_min_s  = 120;   /* "every few minutes of silence" */
    c->idle_max_s  = 300;
}

/* Resolve genre + metal overlay into a flat profile. Main loop only. */
static void resolve_profile(PetSeqShadow *sh, uint32_t *rng)
{
    const PetSeqControl *c = &sh->ctl;
    PetSeqProfile *p = &sh->prof;
    uint8_t genre = c->genre < GENRE_COUNT ? c->genre : GENRE_NONE;
    MetalStage stage = pet_metal_stage(c->sickness);
    GenreDef d = k_genres[genre];
    uint8_t mode, mode_alt;

    if (genre == GENRE_BLACK_METAL) stage = METAL_OVERLORD;

    /* --- progressive "Sickness" overlay ---------------------------- */
    if (stage == METAL_GRUNGE) {
        d.mode = PET_MODE_BLUES; d.mode_alt = PET_MODE_BLUES; d.alt_every = 0;
    } else if (stage == METAL_THRASH) {
        d.flags = (d.flags & ~(uint32_t)(PSF_POLY_LOOPS | PSF_TREM_BELL |
                   PSF_ARP16 | PSF_WT_RUNS | PSF_SWELLS | PSF_CHORDS))
                | PSF_CHUG | PSF_SUB_OCT;
        d.mode = PET_MODE_AEOLIAN; d.alt_every = 0; d.root_pc = 0xFF;
        d.base_oct = 3; d.step = 6; d.swing = 0; d.beat = 24; d.beats = 4;
        d.note_len = 2; d.density = 140;
        d.drum_style = DS_CHUG; d.drum_step = 6; d.drum_swing = 0;
    } else if (stage == METAL_OVERLORD) {
        d = k_genres[GENRE_BLACK_METAL];
    }

    /* Junkyard Folk alternates 3/4 and 6/8 */
    if (genre == GENRE_JUNKYARD_FOLK && stage < METAL_THRASH && c->folk_six_eight) {
        d.beat = 36; d.beats = 2; d.drum_style = DS_SIX_EIGHT;
    }

    mode     = (d.mode     == PET_MODE_DAY) ? c->day_mode : d.mode;
    mode_alt = (d.mode_alt == PET_MODE_DAY) ? mode        : d.mode_alt;
    if (mode     >= PET_MODE_COUNT) mode     = PET_MODE_IONIAN;
    if (mode_alt >= PET_MODE_COUNT) mode_alt = mode;

    pet_zero(p, sizeof *p);
    p->flags       = d.flags;
    p->scale       = pet_scales[mode];
    p->scale_alt   = pet_scales[mode_alt];
    p->mode        = mode;
    p->mode_alt    = mode_alt;
    p->alt_every   = d.alt_every;
    p->root_pc     = (uint8_t)((d.root_pc == 0xFF ? c->day_root_pc : d.root_pc) % 12u);
    p->root_midi   = (uint8_t)((d.base_oct + 1u) * 12u + p->root_pc);
    p->span        = d.span ? d.span : 1;
    p->density     = d.density;
    p->step        = d.step ? d.step : 12;
    p->swing       = d.swing < p->step ? d.swing : 0;
    p->beat        = d.beat ? d.beat : 24;
    p->beats       = d.beats ? d.beats : 4;
    p->note_len    = d.note_len ? d.note_len : 1;
    p->chord_tones = d.chord_tones;
    pet_copy(p->prog, d.prog, sizeof p->prog);
    p->prog_bars   = d.prog_bars;
    if (genre == GENRE_NONE && stage == METAL_COZY && mode <= PET_MODE_LOCRIAN) {
        /* a baby or teen: each mode's own chords, around the one that makes it itself (scale degrees) */
        static const int8_t baby[7][2] = {   /* a two-chord vamp */
            {0, 3}, {0, 3}, {0, 1}, {0, 1}, {0, 6}, {0, 5}, {0, 1} };
        static const int8_t teen[7][4] = {
            {0, 5, 3, 4},   /* Ionian:     I  vi  IV  V    */
            {0, 3, 6, 0},   /* Dorian:     i  IV  bVII i   */
            {0, 1, 2, 1},   /* Phrygian:   i  bII bIII bII */
            {0, 1, 4, 0},   /* Lydian:     I  II  V   I    */
            {0, 6, 3, 0},   /* Mixolydian: I  bVII IV I    */
            {0, 5, 2, 6},   /* Aeolian:    i  bVI bIII bVII */
            {0, 1, 4, 1} }; /* Locrian:    i° bII bV  bII  */
        uint8_t i;
        for (i = 0; i < 4u; i++) p->prog[i] = c->growth == 0 ? baby[mode][i & 1u] : teen[mode][i];
        p->prog_bars = 1;
    }
    p->chaos_floor = d.chaos_floor;
    p->drive       = (uint8_t)stage;
    p->drum_step   = d.drum_step;
    p->drum_swing  = d.drum_swing;
    if (stage >= METAL_THRASH || (d.flags & PSF_SUB_OCT)) p->flags |= PSF_SUB_OCT;
    if (stage == METAL_OVERLORD) p->flags |= PSF_WIND;

    build_drums(p, d.drum_style, c, rng, (uint16_t)(p->beat * p->beats));

    {   /* the song form: the grown-up genre's own; a teen sings AABA, a baby a tune and its echo */
        static const uint8_t by_genre[GENRE_COUNT] = {
            [GENRE_NONE] = FORM_TEEN, [GENRE_JAZZ_CAT] = FORM_JAZZ, [GENRE_BLACK_METAL] = FORM_METAL,
            [GENRE_CLUB_DJ] = FORM_DJ, [GENRE_JUNKYARD_FOLK] = FORM_FOLK,
            [GENRE_AMBIENT_SPACE] = FORM_AMBIENT, [GENRE_CHIPTUNE] = FORM_CHIP,
            [GENRE_VELVET_CROONER] = FORM_CROONER };
        uint8_t f = by_genre[genre];
        const FormDef *fd;
        if (stage == METAL_OVERLORD) f = FORM_METAL;
        else if (stage >= METAL_GRUNGE) f = FORM_GRUNGE;
        else if (genre == GENRE_NONE && c->growth == 0) f = FORM_BABY;
        fd = &k_forms[f];
        p->form_len  = fd->len;
        p->form_solo = fd->solo;
        pet_copy(p->form, fd->s, sizeof p->form);
    }
}

/* ====================================================================== */
/* Main-loop API                                                          */
/* ====================================================================== */
void pet_seq_init(PetSeq *s, uint32_t seed)
{
    PetSeqControl c;
    pet_zero(s, sizeof *s);
    s->rng      = seed ? seed : 0x9E3779B9u;
    s->main_rng = s->rng ^ 0xA5A5A5A5u;
    if (!s->main_rng) s->main_rng = 1;
    s->reg        = 0xACE1u;
    s->quiet_bars = LOCK_HOLD_BARS;
    pet_seq_control_defaults(&c);
    pet_seq_apply(s, &c);
    /* first block adopts it immediately */
    pet_copy_r(&s->live, &s->pending, sizeof s->live);
    s->applied_ver = s->pending_ver;
    s->ppb = (uint16_t)(s->live.prof.beat * s->live.prof.beats);
    s->countdown_q8 = 0;                  /* first pulse at frame 0 */
    s->idle_target  = s->live.idle_min_frames;
    s->params_dirty = 1;
}

void pet_seq_apply(PetSeq *s, const PetSeqControl *c)
{
    PetSeqShadow sh;
    uint16_t bpm;
    uint16_t lo, hi;

    sh.ctl = *c;
    if (sh.ctl.turing_len < 2)  sh.ctl.turing_len = 2;
    if (sh.ctl.turing_len > 16) sh.ctl.turing_len = 16;
    resolve_profile(&sh, &s->main_rng);

    bpm = c->bpm;
    if (bpm < 40)  bpm = 40;
    if (bpm > 240) bpm = 240;
    sh.ctl.bpm = bpm;
    sh.spp_q8 = (PET_SAMPLE_RATE * 60u * 256u) / ((uint32_t)bpm * PET_SEQ_PPQN);

    lo = c->idle_min_s; hi = c->idle_max_s;
    if (lo > 3600) lo = 3600;
    if (hi > 3600) hi = 3600;
    if (hi < lo) hi = lo;
    sh.idle_min_frames = (uint32_t)lo * PET_SAMPLE_RATE;
    sh.idle_span_q     = ((uint32_t)(hi - lo) * PET_SAMPLE_RATE) >> 8;

    /* seqlock write: odd while in progress */
    s->pending_ver++;
    PET_BARRIER();
    s->pending = sh;
    PET_BARRIER();
    s->pending_ver++;
}

void pet_seq_user_activity(PetSeq *s) { s->user_activity++; }
void pet_seq_inspire_now(PetSeq *s)   { s->inspire_force++; }
void pet_seq_hush(PetSeq *s)          { s->hush++; }

void pet_seq_get_status(const PetSeq *s, PetSeqStatus *o)
{
    o->inspirations = s->st_inspirations;
    o->singing = s->st_singing;
    o->locked  = s->st_locked;
    o->degree  = s->st_degree;
    o->root_pc = s->st_root_pc;
    o->mode    = s->st_mode;
    o->bar     = s->st_bar_lo;
    o->beat    = s->st_beat;
}

uint8_t pet_seq_harmony_note(const PetSeq *s, int8_t interval, int8_t octave)
{
    const PetSeqProfile *p = &s->pending.prof;   /* main-owned copy */
    int16_t deg = (int16_t)(s->st_degree + interval + octave * p->scale.count);
    return pet_music_degree_to_note(&p->scale, p->root_midi, deg);
}

/* ====================================================================== */
/* ISR path                                                               */
/* ====================================================================== */
PET_RAM_FUNC static void out(PetSeq *s, uint8_t type, uint8_t lane,
                             uint8_t note, uint8_t vel, uint8_t param,
                             int16_t value, uint16_t len)
{
    PetSeqEvent ev;
    ev.frame = s->cur_frame; ev.type = type; ev.lane = lane;
    ev.note = note; ev.vel = vel; ev.param = param; ev.value = value;
    ev.len = (uint8_t)(len > 255u ? 255u : len);
    s->n_events++;
    s->emit_fn(s->emit_ctx, &ev);
}

PET_RAM_FUNC static void param(PetSeq *s, uint8_t id, int16_t v)
{
    out(s, PET_EV_PARAM, PET_LANE_MELODY, 0, 0, id, v, 0);
}

PET_RAM_FUNC static void note_on(PetSeq *s, uint8_t lane, int16_t note,
                                 uint8_t vel, uint16_t len)
{
    uint8_t i, slot = 0xFF, best = 0;
    if (note < 0 || note > 127) return;
    if (len == 0) len = 1;
    for (i = 0; i < PET_SEQ_MAX_OFFS; i++) {
        PetSeqOff *o = &s->offs[i];
        if (o->left && o->note == (uint8_t)note && o->lane == lane) {
            out(s, PET_EV_NOTE_OFF, lane, o->note, 0, 0, 0, 0); /* retrigger */
            slot = i; break;
        }
        if (!o->left && slot == 0xFF) slot = i;
        if (o->left < s->offs[best].left) best = i;
    }
    if (slot == 0xFF) {                  /* all busy: steal the shortest */
        PetSeqOff *o = &s->offs[best];
        out(s, PET_EV_NOTE_OFF, o->lane, o->note, 0, 0, 0, 0);
        slot = best;
    }
    s->offs[slot].note = (uint8_t)note;
    s->offs[slot].lane = lane;
    s->offs[slot].left = len;
    out(s, PET_EV_NOTE_ON, lane, (uint8_t)note, vel, 0, 0, len);
}

PET_RAM_FUNC static void release_all(PetSeq *s)
{
    uint8_t i;
    for (i = 0; i < PET_SEQ_MAX_OFFS; i++) {
        if (s->offs[i].left) {
            out(s, PET_EV_NOTE_OFF, s->offs[i].lane, s->offs[i].note, 0, 0, 0, 0);
            s->offs[i].left = 0;
        }
    }
}

PET_INLINE uint8_t is_locked(const PetSeq *s)
{
    return (uint8_t)(s->singing && s->quiet_bars < LOCK_HOLD_BARS);
}

/* Classic Turing Machine step: the bit leaving position len-1 feeds back
 * into bit 0, flipped with probability chaos/256. Locked => 0 %: the
 * register loops with period len and becomes a backing riff. */
PET_RAM_FUNC static void turing_clock(PetSeq *s)
{
    const PetSeqProfile *p = &s->live.prof;
    uint8_t  len   = s->live.ctl.turing_len;
    uint8_t  chaos = s->live.ctl.chaos;
    uint16_t bit;

    if (s->breaking) chaos = 150;              /* a break-up bar: the phrase comes apart (even while you play) */
    else if (s->sec_flags & SEC_WILD) chaos = (uint8_t)(chaos < 40u ? 120u : (chaos > 85u ? 255u : chaos * 3u));
    else chaos = (uint8_t)(chaos / 4u);  /* a motif keeps its shape, so a section can come back */
    if (chaos < p->chaos_floor) chaos = p->chaos_floor;
    if (s->band_pcs && chaos < 70u) chaos = 70;   /* leading: it improvises, it doesn't lock to a loop */
    if (is_locked(s) && !s->breaking && !s->band_pcs) chaos = 0;

    bit = (uint16_t)((s->reg >> (len - 1u)) & 1u);
    if (chaos && (uint8_t)(xorshift32_r(&s->rng) >> 24) < chaos) bit ^= 1u;
    s->reg = (uint16_t)((s->reg << 1) | bit);
}

PET_INLINE uint8_t density(const PetSeq *s)   /* the genre's, shaped by the section */
{
    uint32_t d = s->live.prof.density;
    if (s->sec_flags & SEC_SPARSE) d = d * 5u / 8u;
    if (s->sec_flags & SEC_DENSE)  d = d * 3u / 2u;
    return (uint8_t)(d > 255u ? 255u : d);
}

PET_INLINE int16_t reg_degree(const PetSeq *s)
{
    return (int16_t)(((uint16_t)(s->reg & 0xFFu) * s->live.prof.span) >> 8);
}

PET_INLINE const PetScale *cur_scale(const PetSeq *s)
{
    return s->use_alt ? &s->live.prof.scale_alt : &s->live.prof.scale;
}

PET_INLINE int16_t deg_note(const PetSeq *s, int16_t root_off, int16_t deg)
{
    return (int16_t)deg_to_note_r(cur_scale(s),
                    (uint8_t)(s->live.prof.root_midi + root_off), (int16_t)(deg + s->shift));
}

/* --- chords / swells ---------------------------------------------------- */
PET_RAM_FUNC static void play_chord(PetSeq *s, uint16_t len, uint8_t vel)
{
    const PetSeqProfile *p = &s->live.prof;
    int16_t root = p->prog[s->prog_idx & 3u];
    uint8_t t = (p->chord_tones == 5) ? 1 : 0;   /* rootless 9th voicing */
    for (; t < p->chord_tones; t++)
        note_on(s, PET_LANE_HARMONY, deg_note(s, -12, (int16_t)(root + 2 * t)),
                vel, len);
}

/* --- genre step handlers ------------------------------------------------ */
PET_RAM_FUNC static void step_tremolo(PetSeq *s)      /* Overlord, 32nds */
{
    static uint8_t tones[4] = { 0, 2, 4, 7 };
    const PetSeqProfile *p = &s->live.prof;
    if ((s->trem_hits & 7u) == 0) {
        int16_t deg;
        turing_clock(s);
        deg = (int16_t)(p->prog[s->prog_idx & 3u] + tones[(s->reg >> 1) & 3u]);
        s->run_note = (uint8_t)deg_note(s, 0, deg);
        s->st_degree = (int8_t)deg;
        if (p->flags & PSF_SUB_OCT)
            note_on(s, PET_LANE_BASS, (int16_t)(s->run_note - 12), 90, 24);
    }
    note_on(s, PET_LANE_MELODY, s->run_note, (s->trem_hits & 1u) ? 78 : 104, 2);
    s->trem_hits++;
}

PET_RAM_FUNC static void step_chug(PetSeq *s)         /* Thrash, 16ths */
{
    static uint8_t accent_semis[4] = { 0, 1, 6, 0 }; /* root, b2, b5 */
    const PetSeqProfile *p = &s->live.prof;
    int16_t note;
    uint8_t vel, len;

    turing_clock(s);
    if ((s->reg & 0x0300u) == 0x0300u) return;            /* gallop rest */
    if (((s->reg >> 8) & 0xFFu) < density(s)) {
        note = (int16_t)(deg_note(s, 0, 0) + accent_semis[s->reg & 3u]);
        vel = 115; len = 3;
    } else {
        note = deg_note(s, 0, 0); vel = 85; len = 2;      /* palm mute */
    }
    note_on(s, PET_LANE_MELODY, note, vel, len);
    if (p->flags & PSF_SUB_OCT)
        note_on(s, PET_LANE_BASS, (int16_t)(note - 12), vel, len);
    s->st_degree = 0;
}

PET_RAM_FUNC static void step_arp(PetSeq *s)          /* Chiptune 16ths */
{
    static uint8_t tones[4] = { 0, 2, 4, 7 };
    const PetSeqProfile *p = &s->live.prof;
    uint8_t i = s->arp_idx & 3u;
    if (i == 0) {
        turing_clock(s);
        s->arp_gate = (uint8_t)(((s->reg >> 8) & 0xFFu) < density(s));
        s->arp_base = reg_degree(s);
    }
    if (p->flags & PSF_DUTY_SWEEP) param(s, PET_PARAM_DUTY, (int16_t)(i & 1u));
    if (s->arp_gate) {
        int16_t deg = (int16_t)(s->arp_base + tones[i]);
        note_on(s, PET_LANE_MELODY, deg_note(s, 0, deg), i ? 72 : 96, p->note_len);
        s->st_degree = (int8_t)deg;
    }
    s->arp_idx++;
}

PET_RAM_FUNC static void step_poly(PetSeq *s)         /* Ambient loops */
{
    static uint8_t lens[PET_SEQ_POLY_LANES] = { 7, 11, 13 };
    uint8_t i;
    for (i = 0; i < PET_SEQ_POLY_LANES; i++) {
        if (s->poly_pos[i] == 0) {
            int16_t deg;
            turing_clock(s);
            deg = (int16_t)(((s->reg >> (i * 4u)) & 7u) + s->live.prof.prog[s->prog_idx & 3u]);
            if (i == 0) deg = (int16_t)(deg - 7);
            note_on(s, i ? PET_LANE_MELODY : PET_LANE_HARMONY, deg_note(s, 0, deg),
                    (uint8_t)(48 + i * 10), (uint16_t)(lens[i] * s->live.prof.step - 2u));
            if (i) s->st_degree = (int8_t)deg;
        }
        if (++s->poly_pos[i] >= lens[i]) s->poly_pos[i] = 0;
    }
}

PET_RAM_FUNC static void step_bell(PetSeq *s)         /* Velvet 12/8 */
{
    static uint8_t shapes[4][4] = { {0,1,2,3}, {3,2,1,0}, {0,2,1,3}, {1,0,3,2} };
    const PetSeqProfile *p = &s->live.prof;
    if ((s->arp_idx & 3u) == 0) turing_clock(s);   /* the register picks each beat's bell shape */
    int16_t deg = (int16_t)(p->prog[s->prog_idx & 3u] + 2 * shapes[(s->reg >> 12) & 3u][s->arp_idx & 3u] + 7);
    note_on(s, PET_LANE_HARMONY, deg_note(s, 0, deg), (s->arp_idx & 3u) ? 58 : 74, 10);
    s->arp_idx++;
}

/* Bandleader: strong steps (and 3 in 4 of the rest) take a note of your chord; the others a passing note of the
 * scale. Long pads: fewer, longer notes; rhythmic stabs: busy, with little runs up through your chord. */
PET_RAM_FUNC static void step_band(PetSeq *s)
{
    const PetSeqProfile *p = &s->live.prof;
    uint16_t held = s->band_pcs, scale = 0, use;
    uint8_t e = s->band_energy, pcs[12], n = 0, i, pc, root = p->root_pc;
    int16_t note, base = (int16_t)(p->root_midi + 12 - (int16_t)root);   /* C of its melody octave */
    uint16_t len;
    if (s->run_left) {                   /* a run: up through your chord's notes */
        for (i = 1; i <= 12u; i++)
            if (held >> ((s->run_note + i) % 12u) & 1u) break;
        s->run_note = (uint8_t)(s->run_note + i);
        note_on(s, PET_LANE_MELODY, s->run_note, 88, 2);
        s->run_left--;
        return;
    }
    turing_clock(s);
    if ((xorshift32_r(&s->rng) >> 24) >= (e == 0 ? 130u : e == 1 ? 190u : 250u)) return;   /* rest (by chance, not the register: its high bits can sit high) */
    for (i = 0; i < p->scale.count; i++) scale = (uint16_t)(scale | 1u << ((root + p->scale.semis[i]) % 12u));
    use = ((s->mel_step & 1u) == 0 || (s->reg & 3u) != 0) ? held : (uint16_t)(scale & ~held);
    if (!use) use = held;
    for (pc = 0; pc < 12u; pc++) if (use >> pc & 1u) pcs[n++] = pc;
    if (!n) return;
    pc = pcs[(s->reg >> 4) % n];
    note = (int16_t)(base + pc + ((s->reg >> 10) & 1u ? 12 : 0));
    len = (uint16_t)(e == 0 ? p->note_len * 3u + 2u : e == 1 ? p->note_len : 2u);
    note_on(s, PET_LANE_MELODY, note, (uint8_t)(s->mel_step == 0 ? 108 : 90), len);
    s->st_degree = (int8_t)pc;
    if (e == 2 && (xorshift32_r(&s->rng) >> 24) < 40u) { s->run_left = 3; s->run_note = (uint8_t)note; }
}

PET_RAM_FUNC static void step_melody(PetSeq *s)
{
    const PetSeqProfile *p = &s->live.prof;
    uint32_t f = p->flags;
    int16_t deg, note;
    uint8_t vel;

    if (s->cadence) {                          /* the last bar: home, held, and done */
        if (s->mel_step == 0) {
            uint16_t len = (uint16_t)(s->ppb > 8u ? s->ppb - 6u : 2u);
            note_on(s, PET_LANE_MELODY, deg_note(s, 0, 0), 100, len);
            note_on(s, PET_LANE_HARMONY, deg_note(s, -12, 4), 60, len);
            if (f & (PSF_OCT_BASS | PSF_SUB_OCT)) note_on(s, PET_LANE_BASS, deg_note(s, -24, 0), 96, len);
            s->st_degree = 0;
        }
        return;
    }
    if (s->band_pcs) { step_band(s); return; }   /* you lead: it solos over your chords */
    if (f & PSF_OCT_BASS) {
        int16_t root = deg_note(s, -24, p->prog[s->prog_idx & 3u]);
        uint8_t odd = s->mel_step & 1u;
        note_on(s, PET_LANE_BASS, (int16_t)(root + (odd ? 12 : 0)), odd ? 90 : 112, 3);
    }
    if (f & PSF_POLY_LOOPS) { step_poly(s);    return; }
    if (f & PSF_TREMOLO)    { step_tremolo(s); return; }
    if (f & PSF_CHUG)       { step_chug(s);    return; }
    if (f & PSF_ARP16)      { step_arp(s);     return; }
    if (f & PSF_TREM_BELL)  step_bell(s);      /* then sparse crooning */

    if (s->run_left) {                         /* Jazz whole-tone run */
        s->run_note = (uint8_t)(s->run_note + 2u);
        note_on(s, PET_LANE_MELODY, s->run_note, 84, p->note_len);
        s->run_left--;
        return;
    }

    turing_clock(s);
    if (((s->reg >> 8) & 0xFFu) >= density(s)) return;  /* rest */

    deg  = reg_degree(s);
    note = deg_note(s, 0, deg);
    vel  = (uint8_t)((s->mel_phase == 0 && s->beat_phase == 0)
                     ? (s->beat_idx == 0 ? 112 : 100) : 86);
    note_on(s, PET_LANE_MELODY, note, vel, p->note_len);
    s->st_degree = (int8_t)deg;

    if ((f & PSF_WT_RUNS) && (xorshift32_r(&s->rng) >> 24) < 18u) {
        s->run_left = 3; s->run_note = (uint8_t)note;
    }
    if ((f & PSF_M2_CLUSTER) && (xorshift32_r(&s->rng) >> 24) < 14u)
        note_on(s, PET_LANE_HARMONY, (int16_t)(note + 1), (uint8_t)(vel - 24),
                (uint16_t)(p->note_len / 2u + 1u));
    if ((f & PSF_FIFTHS) && (s->reg & 0x10u))
        note_on(s, PET_LANE_HARMONY, deg_note(s, 0, (int16_t)(deg + 4)),
                (uint8_t)(vel - 16), p->note_len);
}

PET_RAM_FUNC static void step_drums(PetSeq *s)
{
    const PetSeqProfile *p = &s->live.prof;
    uint8_t i = s->drum_idx, lane;
    uint8_t thump_res = (s->live.ctl.resident == ENGINE_THUMP_DRUM);

    if (thump_res) turing_clock(s);   /* Thump's "voice" is the groove */
    for (lane = 0; lane < PET_SEQ_DRUM_LANES; lane++) {
        if ((p->drum_mask[lane] >> i) & 1u) {
            uint8_t vel = p->drum_vel[lane];
            if (lane == 2 && thump_res && ((s->reg >> (i & 7u)) & 1u))
                vel = (uint8_t)(vel + 25);            /* Turing hat accents */
            out(s, PET_EV_DRUM, PET_LANE_DRUM, p->drum_note[lane], vel, 0, 0, 0);
        }
    }
    if (s->breaking && p->drum_steps >= 8u && i >= p->drum_steps - p->drum_steps / 4u)
        out(s, PET_EV_DRUM, PET_LANE_DRUM, PET_DRUM_SNARE,
            (uint8_t)(60u + (i - (p->drum_steps - p->drum_steps / 4u)) * 8u), 0, 0, 0);   /* a fill */
    /* Turing ghost snares: deterministic from the register, so they
     * repeat exactly when the accompaniment lock holds it. */
    if (thump_res && (i & 1u) && !((p->drum_mask[1] >> i) & 1u) &&
        ((s->reg >> (i & 15u)) & 1u) && p->drum_mask[0])
        out(s, PET_EV_DRUM, PET_LANE_DRUM, PET_DRUM_SNARE, 38, 0, 0, 0);
}

/* --- song form ----------------------------------------------------------- */
PET_RAM_FUNC static void section_begin(PetSeq *s, uint8_t idx)
{
    const PetSeqProfile *p = &s->live.prof;
    const PetSection *sec;
    uint8_t L;
    if (!p->form_len) return;
    if (idx >= p->form_len) idx = 0;
    sec = &p->form[idx];
    L = (uint8_t)(sec->letter & 3u);
    s->sec = idx;
    s->sec_new = 1;
    s->sec_left = sec->bars ? sec->bars : 1u;
    s->shift = sec->shift;
    s->sec_flags = sec->flags;
    if (p->form_solo && (s->loops & 1u) && !(sec->flags & SEC_DRUMS_ONLY)) s->sec_flags |= SEC_WILD;
    if (!(s->seen & (1u << L))) {              /* a new motif */
        uint16_t r = (uint16_t)(xorshift32_r(&s->rng) >> 16);
        s->seeds[L] = r ? r : 0xACE1u;
        s->seen = (uint8_t)(s->seen | (1u << L));
    }
    s->reg = s->seeds[L];                      /* the motif comes back */
    if ((sec->flags & SEC_VARY) && s->reg)     /* ...a little changed: one step flipped */
        s->reg ^= (uint16_t)(1u << (xorshift32_r(&s->rng) >> 28 & 7u));
    if (!s->reg) s->reg = 0xACE1u;
    if (idx == 0) s->prog_idx = s->prog_count = 0;   /* the chords start over with the song */
    s->arp_idx = s->trem_hits = s->run_left = 0;
    pet_zero_r(s->poly_pos, sizeof s->poly_pos);
}

PET_RAM_FUNC static void forget_loops(PetSeq *s);
PET_RAM_FUNC static void song_begin(PetSeq *s)
{
    s->seen = 0; s->loops = 0; s->cadence = 0; s->breaking = 0;
    forget_loops(s);
    section_begin(s, 0);
}

/* At each new bar while singing: on through the form. Returns 0 when the song is over. */
PET_RAM_FUNC static uint8_t form_bar(PetSeq *s)
{
    const PetSeqProfile *p = &s->live.prof;
    uint8_t keep_going = (uint8_t)(s->live.ctl.run_mode == PET_RUN_CONTINUOUS || is_locked(s));
    if (!p->form_len) return 1;
    if (s->cadence) return 0;                  /* the held last note has rung */
    if (s->sec_left && --s->sec_left) return 1;
    if (is_locked(s)) {                        /* you're playing along: it holds this section as a backing loop */
        s->sec_left = p->form[s->sec].bars ? p->form[s->sec].bars : 1u;
        return 1;
    }
    if (s->sec + 1u < p->form_len) { section_begin(s, (uint8_t)(s->sec + 1u)); return 1; }
    if (!keep_going) {                         /* the end: one bar on the home note */
        s->cadence = 1; s->shift = 0; s->sec_flags = 0;
        return 1;
    }
    s->loops++;                                /* round again: a fresh bridge; every other time a fresh hook */
    s->seen = (uint8_t)((s->loops & 1u) ? 1u : 0u);
    section_begin(s, 0);
    return 1;
}

/* --- ear fatigue ---------------------------------------------------------- */
/* A Turing register that comes round to the same state at a bar start is playing
 * the same phrase again (a loop of 1, 2 or 4 bars). After 4 plays in a row, the
 * next bar is a break-up: the register mutates freely and the drums fill. Then
 * the phrase comes back, and may play 4 more times.                        */
#define MAX_PLAYS 4u
PET_RAM_FUNC static void forget_loops(PetSeq *s)
{
    uint8_t i;
    for (i = 0; i < 4u; i++) s->bar_regs[i] = (uint16_t)(0x5A5Au + i);   /* matches nothing real twice */
    s->loop_bars = 0;
}
PET_RAM_FUNC static void watch_repeats(PetSeq *s)
{
    uint8_t per = 0, i;
    if (s->breaking) {                          /* the break is over: the phrase returns */
        s->breaking = 0;
        s->reg = s->break_save;
        forget_loops(s);
        s->bar_regs[0] = s->reg;                /* this is its first play again */
        return;
    }
    if (s->cadence) return;
    if      (s->reg == s->bar_regs[0]) per = 1;
    else if (s->reg == s->bar_regs[1]) per = 2;
    else if (s->reg == s->bar_regs[3]) per = 4;
    for (i = 3; i; i--) s->bar_regs[i] = s->bar_regs[i - 1];
    s->bar_regs[0] = s->reg;
    if (!per) { s->loop_bars = 0; return; }
    if (++s->loop_bars > per * (MAX_PLAYS - 1u)) {   /* its first bar would start a 5th play */
        s->breaking = 1;                        /* it would be the 5th time: break it up */
        s->break_save = s->reg;
        s->st_breaks++;
    }
}

/* --- bar & phrase logic ------------------------------------------------- */
PET_RAM_FUNC static void start_phrase(PetSeq *s)
{
    uint32_t r = xorshift32_r(&s->rng);
    s->singing = 1;
    s->inspire_req = 0;
    s->phrase_bars_left = (uint8_t)(4u + (r & 3u) + ((r >> 2) & 1u)); /* 4..8, if there's no form */
    s->reg = (uint16_t)(r >> 16);
    if (!s->reg) s->reg = 0xACE1u;
    s->quiet_bars = LOCK_HOLD_BARS;
    s->arp_idx = s->trem_hits = s->run_left = 0;
    pet_zero_r(s->poly_pos, sizeof s->poly_pos);
    song_begin(s);
    s->st_inspirations++;
    param(s, PET_PARAM_INSPIRE, 1);
    if (s->live.prof.flags & PSF_SWELLS)
        play_chord(s, (uint16_t)(s->ppb * (s->live.prof.prog_bars ? s->live.prof.prog_bars : 1u) - 4u), 52);
}

PET_RAM_FUNC static void end_phrase(PetSeq *s)
{
    uint32_t r = xorshift32_r(&s->rng);
    s->singing = 0;
    s->cadence = 0; s->shift = 0; s->sec_flags = 0; s->breaking = 0;
    release_all(s);
    param(s, PET_PARAM_INSPIRE, 0);
    s->idle_frames = 0;
    s->idle_target = s->live.idle_min_frames +
                     (((r >> 20) * s->live.idle_span_q) >> 4);
}

PET_RAM_FUNC static void bar_start(PetSeq *s)
{
    const PetSeqProfile *p = &s->live.prof;
    uint8_t chord_changed = 0;

    s->sec_new = 0;
    /* progression & alternate-mode bars */
    if (p->prog_bars && s->bar > 0 && ++s->prog_count >= p->prog_bars) {
        s->prog_count = 0;
        s->prog_idx = (uint8_t)((s->prog_idx + 1u) & 3u);
        chord_changed = 1;
    }
    s->use_alt = 0;
    if (p->alt_every && s->bar > 0 && ++s->alt_count >= p->alt_every) {
        s->alt_count = 0; s->use_alt = 1;
    }

    if (s->live.ctl.run_mode == PET_RUN_CONTINUOUS) {
        if (!s->singing) {
            s->singing = 1; s->quiet_bars = LOCK_HOLD_BARS;
            chord_changed = 1;                   /* open with a swell */
            song_begin(s);
        } else if (form_bar(s) && s->sec_left == (p->form_len ? p->form[s->sec].bars : 0u)) chord_changed = 1;
        if (s->quiet_bars < LOCK_HOLD_BARS) s->quiet_bars++;
    } else if (s->singing) {
        if (s->quiet_bars < LOCK_HOLD_BARS) s->quiet_bars++;   /* hold loop */
        if (p->form_len) {
            if (!form_bar(s)) end_phrase(s);
            else if (!s->cadence && s->sec_left == p->form[s->sec].bars) chord_changed = 1;
        } else if (s->quiet_bars >= LOCK_HOLD_BARS && s->phrase_bars_left && --s->phrase_bars_left == 0)
            end_phrase(s);
    }
    if (s->singing && !s->cadence) {
        uint8_t was_break = s->breaking;
        watch_repeats(s);
        if (was_break && s->sec_new) {
            /* a new section began on this bar: it brings its own motif, not the one before the break */
            s->reg = s->seeds[p->form[s->sec].letter & 3u];
            s->bar_regs[0] = s->reg;
        }
    }
    if (!s->singing && s->inspire_req) start_phrase(s);
    else if (s->singing && chord_changed && (p->flags & PSF_SWELLS))
        play_chord(s, (uint16_t)(s->ppb * p->prog_bars - 4u), 52);

    if (s->singing && (p->flags & PSF_TREM_BELL)) param(s, PET_PARAM_TREMOLO, 48);
}

PET_RAM_FUNC static void beat_start(PetSeq *s)
{
    const PetSeqProfile *p = &s->live.prof;
    if (!s->singing) return;
    if (p->flags & PSF_SIDECHAIN) param(s, PET_PARAM_DUCK, 100);
    if (p->flags & PSF_FORMANT)   param(s, PET_PARAM_FORMANT, (int16_t)(s->reg & 0x3FFu));
    if ((p->flags & PSF_CHORDS) && p->chord_tones)
        play_chord(s, (uint16_t)(p->beat - 2u), 60);
}

PET_RAM_FUNC static void pulse(PetSeq *s)
{
    const PetSeqProfile *p = &s->live.prof;
    uint8_t i;

    for (i = 0; i < PET_SEQ_MAX_OFFS; i++) {
        PetSeqOff *o = &s->offs[i];
        if (o->left && --o->left == 0)
            out(s, PET_EV_NOTE_OFF, o->lane, o->note, 0, 0, 0, 0);
    }

    if (s->params_dirty) {
        s->params_dirty = 0;
        param(s, PET_PARAM_DRIVE,   p->drive);
        param(s, PET_PARAM_SUB_OCT, (p->flags & PSF_SUB_OCT) ? 1 : 0);
        param(s, PET_PARAM_WIND,    (p->flags & PSF_WIND) ? 40 : 0);
        if (!(p->flags & PSF_TREM_BELL)) param(s, PET_PARAM_TREMOLO, 0);
    }

    if (s->pulse_in_bar == 0) bar_start(s);
    if (s->beat_phase == 0)   beat_start(s);

    if (s->singing) {
        uint8_t at = (s->mel_step & 1u) ? p->swing : 0;
        if (s->mel_phase == at && s->live.ctl.resident != ENGINE_THUMP_DRUM &&
            !(s->sec_flags & SEC_DRUMS_ONLY) && !s->mel_mute)
            step_melody(s);
        if (p->drum_steps && s->drum_idx < p->drum_steps && !(s->sec_flags & SEC_NO_DRUMS) &&
            !(s->cadence && s->drum_idx > 0)) {    /* the last bar: one final hit */
            uint8_t dat = (s->drum_idx & 1u) ? p->drum_swing : 0;
            if (s->drum_phase == dat) step_drums(s);
        }
    }

    /* advance counters */
    if (++s->mel_phase  >= p->step)  { s->mel_phase = 0;  s->mel_step++; }
    if (p->drum_step && ++s->drum_phase >= p->drum_step) { s->drum_phase = 0; s->drum_idx++; }
    if (++s->beat_phase >= p->beat)  { s->beat_phase = 0; s->beat_idx++; }
    if (++s->pulse_in_bar >= s->ppb) {
        s->pulse_in_bar = 0;
        s->mel_phase = s->mel_step = 0;
        s->drum_phase = s->drum_idx = 0;
        s->beat_phase = s->beat_idx = 0;
        s->bar++;
    }
}

PET_RAM_FUNC static void adopt_control(PetSeq *s)
{
    uint32_t v = s->pending_ver;
    PetSeqShadow tmp;
    const PetSeqProfile *p;

    if (v == s->applied_ver || (v & 1u)) return;   /* nothing / mid-write */
    PET_BARRIER();
    pet_copy_r(&tmp, &s->pending, sizeof tmp);
    PET_BARRIER();
    if (s->pending_ver != v) return;               /* torn: retry later  */
    pet_copy_r(&s->live, &tmp, sizeof tmp);
    s->applied_ver = v;

    p = &s->live.prof;
    s->ppb = (uint16_t)(p->beat * p->beats);
    if (s->pulse_in_bar >= s->ppb) s->pulse_in_bar = 0;
    if (s->mel_phase  >= p->step) s->mel_phase = 0;
    if (s->beat_phase >= p->beat) s->beat_phase = 0;
    if (p->drum_step && s->drum_phase >= p->drum_step) s->drum_phase = 0;
    if (s->countdown_q8 > s->live.spp_q8) s->countdown_q8 = s->live.spp_q8;
    s->params_dirty = 1;
    if (!s->singing) {                   /* new idle-gap range applies now */
        uint32_t r = xorshift32_r(&s->rng);
        s->idle_target = s->live.idle_min_frames +
                         (((r >> 20) * s->live.idle_span_q) >> 4);
    }
}

PET_RAM_FUNC
PET_RAM_FUNC uint16_t pet_seq_process(PetSeq *s, uint16_t nframes, PetSeqEmitFn emit, void *ctx)
{
    uint32_t end_q8 = (uint32_t)nframes << 8;
    uint32_t t = 0;
    uint32_t ua, fc;

    s->emit_fn = emit; s->emit_ctx = ctx; s->n_events = 0; s->cur_frame = 0;
    adopt_control(s);

    /* user activity -> idle reset + accompaniment lock */
    ua = s->user_activity;
    if (ua != s->user_seen) {
        s->user_seen = ua;
        s->idle_frames = 0;
        if (s->singing) s->quiet_bars = 0;     /* lock: mutation -> 0 % */
        else if (s->inspire_req == 1) s->inspire_req = 0;
    }
    if (s->hush != s->hush_seen) {           /* hushed: a song in progress ends at once */
        s->hush_seen = s->hush;
        s->inspire_req = 0;
        if (s->singing && s->live.ctl.run_mode == PET_RUN_IDLE) end_phrase(s);
    }
    fc = s->inspire_force;
    if (fc != s->force_seen) { s->force_seen = fc; if (!s->singing) s->inspire_req = 2; }

    if (s->live.ctl.run_mode == PET_RUN_IDLE && !s->singing && !s->inspire_req) {
        s->idle_frames += nframes;
        if (s->idle_frames >= s->idle_target) s->inspire_req = 1;
    }

    while (t + s->countdown_q8 < end_q8) {
        t += s->countdown_q8;
        s->countdown_q8 = s->live.spp_q8;
        s->cur_frame = (uint16_t)(t >> 8);
        pulse(s);
    }
    s->countdown_q8 -= (end_q8 - t);

    s->st_singing = s->singing;
    s->st_locked  = is_locked(s);
    s->st_root_pc = s->live.prof.root_pc;
    s->st_mode    = s->use_alt ? s->live.prof.mode_alt : s->live.prof.mode;
    s->st_home_mode = s->live.prof.mode;
    s->st_bar_lo  = (uint16_t)s->bar;
    s->st_section = s->live.prof.form_len ? s->live.prof.form[s->sec].letter : 0;
    {
        int8_t ch = (int8_t)(s->live.prof.prog[s->prog_idx & 3u] + s->shift);
        if (ch != s->st_chord) { s->st_chord = ch; s->st_chord_n++; }
    }
    s->st_beat    = s->beat_idx;
    return s->n_events;
}

void pet_seq_band(PetSeq *s, uint16_t pcs, uint8_t energy)
{
    s->band_energy = energy > 2u ? 2u : energy;
    s->band_pcs = (uint16_t)(pcs & 0xFFFu);
}
void pet_seq_mute_melody(PetSeq *s, int mute) { s->mel_mute = mute ? 1u : 0u; }
