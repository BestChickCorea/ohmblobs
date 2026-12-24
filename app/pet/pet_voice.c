/* SPDX-License-Identifier: MPL-2.0 */
/* pet_voice: see pet_voice.h. */
/* fastmath's helpers are static inline, not always_inline: one the compiler leaves out of line lands in flash, which
 * the voices (RAM code) can't call. On the device they are made always_inline here, before anything else includes them. */
#if !defined(PLAT_HOST) && !defined(PLAT_WEB) && !defined(PET_TEST)
#include <stdint.h>                      /* (first: only fastmath's own functions get the attribute) */
#define inline inline __attribute__((always_inline))   /* (JieLi's clang has no #pragma clang attribute) */
#include "fastmath.h"
#undef inline
#else
#include "fastmath.h"
#endif
#include "pet_voice.h"
#include "pet_config.h"
#include "pet_types.h"
#include "pet_seq.h"
#include "plat.h"                        /* PLAT_POOL: the echo's line in the pool, not the 96 KB of .bss */

#define TWO_PI 6.2831853f

typedef struct {
    float a, d, s, r;                    /* seconds, sustain 0..1 */
} adsr_t;

typedef struct {
    const char *name;
    adsr_t env;
    float p[4];                          /* the engine's own: see each engine */
    float vib;                           /* vibrato depth in semitones, fading in (0: none) */
    uint8_t engine;
    float level;                         /* its loudness: 1.0 as made, your edit changes it */                      /* (your instruments: the engine that plays it) */
} preset_t;

/* Preset DNA: name, envelope, engine parameters.
 * Algor (FM):      p0 ratio, p1 index, p2 index decay (s), p3 feedback
 * Bellows (VA):    p0 cutoff (Hz), p1 resonance 0..1, p2 env amount (oct), p3 square mix
 * Spline (WT):     p0 morph 0..3, p1 scan depth, p2 scan rate (Hz), p3 formant amount
 * Thump (drums):   p0 pitch drop (oct), p1 noise 0..1, p2 decay (s), p3 tone */
static const preset_t PRESETS_DNA[ENGINE_COUNT][PV_PRESETS] = {
    {{"GLASS HARP", {0.004f, 1.2f, 0.0f, 1.0f}, {3.5f, 2.2f, 0.9f, 0.0f}, 0.0f, 0, 1.0f},
     {"E-PIANO", {0.002f, 1.6f, 0.15f, 0.5f}, {1.0f, 1.6f, 0.5f, 0.1f}, 0.0f, 0, 1.0f},
     {"CHAPEL BELL", {0.001f, 2.5f, 0.0f, 1.6f}, {1.41f, 3.0f, 1.8f, 0.0f}, 0.0f, 0, 1.0f},
     {"TIN ROBOT", {0.003f, 0.4f, 0.4f, 0.2f}, {2.76f, 4.0f, 0.25f, 0.35f}, 0.0f, 0, 1.0f}},
    {{"WARM BRASS", {0.03f, 0.5f, 0.7f, 0.35f}, {900.0f, 0.25f, 2.0f, 0.0f}, 0.0f, 0, 1.0f},
     {"ACID LEAD", {0.002f, 0.25f, 0.4f, 0.12f}, {500.0f, 0.82f, 3.5f, 0.6f}, 0.0f, 0, 1.0f},
     {"WARM SUB", {0.01f, 0.4f, 0.8f, 0.25f}, {420.0f, 0.1f, 1.0f, 1.0f}, 0.0f, 0, 1.0f},
     {"COZY PAD", {0.6f, 1.0f, 0.8f, 1.4f}, {1300.0f, 0.15f, 0.6f, 0.3f}, 0.0f, 0, 1.0f}},
    {{"VOWEL PAD", {0.25f, 0.8f, 0.7f, 0.9f}, {1.0f, 0.8f, 0.35f, 0.8f}, 0.0f, 0, 1.0f},
     {"DIGI SWEEP", {0.01f, 0.6f, 0.5f, 0.4f}, {2.0f, 1.0f, 1.2f, 0.0f}, 0.0f, 0, 1.0f},
     {"GLASS PAD", {0.4f, 1.2f, 0.6f, 1.2f}, {0.4f, 0.4f, 0.2f, 0.3f}, 0.0f, 0, 1.0f},
     {"WHISTLE", {0.05f, 0.3f, 0.8f, 0.3f}, {0.0f, 0.1f, 5.0f, 0.0f}, 0.0f, 0, 1.0f}},
    {{"808 BOOM", {0.001f, 0.35f, 0.0f, 0.2f}, {1.5f, 0.05f, 0.45f, 0.2f}, 0.0f, 0, 1.0f},
     {"LO-FI KIT", {0.001f, 0.2f, 0.0f, 0.1f}, {1.0f, 0.35f, 0.22f, 0.6f}, 0.0f, 0, 1.0f},
     {"CLAP TOMS", {0.001f, 0.25f, 0.0f, 0.15f}, {0.7f, 0.6f, 0.3f, 0.4f}, 0.0f, 0, 1.0f},
     {"WOOD BLOCK", {0.001f, 0.08f, 0.0f, 0.05f}, {0.3f, 0.0f, 0.09f, 1.0f}, 0.0f, 0, 1.0f}},
};

/* your instruments: presets of the four engines, voiced as acoustic things (a cabin's instruments), played clean:
 * no Sickness drive, no chip, no formant from the pet */
static preset_t INSTRUMENTS[PV_INSTRUMENTS] = {   /* (in RAM: the render reads them) */
    {"UPRIGHT PIANO", {0.002f, 1.9f, 0.0f, 0.35f}, {1.0f, 1.7f, 0.45f, 0.08f}, 0.0f, ENGINE_ALGOR_FM, 1.0f},
    {"KALIMBA", {0.001f, 0.9f, 0.0f, 0.5f}, {6.3f, 1.1f, 0.035f, 0.0f}, 0.0f, ENGINE_ALGOR_FM, 1.0f},
    {"GLOCKENSPIEL", {0.001f, 2.4f, 0.0f, 1.2f}, {3.5f, 0.8f, 0.25f, 0.0f}, 0.0f, ENGINE_ALGOR_FM, 1.0f},
    {"PUMP ORGAN", {0.08f, 0.3f, 0.85f, 0.2f}, {0.25f, 0.15f, 0.3f, 0.35f}, 0.08f, ENGINE_SPLINE_WT, 1.0f},
    {"PORCH BANJO", {0.001f, 0.45f, 0.0f, 0.15f}, {1100.0f, 0.35f, 3.0f, 0.5f}, 0.0f, ENGINE_BELLOWS_VA, 1.0f},
    {"MUSICAL SAW", {0.35f, 0.5f, 0.9f, 0.6f}, {0.0f, 0.0f, 0.1f, 0.0f}, 0.35f, ENGINE_SPLINE_WT, 1.0f},
    {"POCKET SYNTH", {0.004f, 0.3f, 0.6f, 0.2f}, {1600.0f, 0.55f, 1.5f, 0.7f}, 0.0f, ENGINE_BELLOWS_VA, 1.0f},
};

typedef struct {
    uint8_t on, held, lane, note, eng, clean;   /* clean: your instrument, untouched by the pet's state */
    const preset_t *P;                   /* the timbre it started with: the resident's, or a friend's on HARMONY */
    float vel, inc, ph, ph2, fb, env, t, idx;
    uint32_t stage;                      /* 0 attack 1 decay 2 sustain 3 release 4 idle */
    float lp, bp;                        /* SVF state */
    uint32_t age;
} voice_t;

typedef struct {
    uint8_t on, kind;                    /* 0 kick 1 snare 2 hat 3 open hat 4 rim 5 ride 6 noise */
    float t, vel, ph, hp;
} drum_t;

static preset_t PRESETS[ENGINE_COUNT][PV_PRESETS];   /* in use: the DNA, with your edits */

static float sr = 44117.647f, isr = 1.0f / 44117.647f;
static uint32_t mixhelp = 1, vmax = PV_VOICES, shed;   /* shed: load shedding's level (pv_quality) */
static float comp_env, comp_g = 1.0f, lim_g = 1.0f, air_l, air_r, dc_l, dc_r, dcx_l, dcx_r;
static float lvl_pet, lvl_you, bal_pet = 1.0f, bal_you = 1.0f;   /* the mix helper's evener */
static uint32_t eng, pre, vis_eng = 0xFFu;   /* the resident's species, and a visiting friend's (0xFF: none) */
static uint32_t player_src;                    /* what your keys play (pv_player) */
static float rain, rain_lp, drop;              /* rain on the roof: a hiss, and drops */
static float echo_amt = 0.18f, echo_fb = 0.35f, ptone = 0.5f;
static volatile float vis_mouth;

/* the talkers: a pulse through three formant filters, syllable by syllable (consonant, vowel, a breath between) */
typedef struct {
    volatile uint8_t on;
    uint8_t nsyl, syl, contour, species;
    float t, len, f0, ph, env, shift, pitch;
    float fc[3], ft[3], lp[3], bp[3], k[3];
    uint32_t seed, n;
    float level;
} talker_t;
static talker_t talk[2];
static float VOWELS[5][3] = {{730, 1090, 2440}, {530, 1840, 2480}, {270, 2290, 3010}, {570, 840, 2410},
                                   {300, 870, 2240}};    /* a, e, i, o, u (Hz) */
static float TALK_PITCH[4] = {300.0f, 150.0f, 240.0f, 120.0f};    /* Algor, Bellows, Spline, Thump */
static float TALK_SHIFT[4] = {1.25f, 0.85f, 1.1f, 0.8f};          /* small and bright .. big and round */
static volatile float player_level;
static const preset_t *P = &PRESETS[0][0];
static voice_t v[PV_VOICES];
static drum_t dr[6];
static uint32_t age, rng = 74565u;   /* (a seed; written in decimal: the build checks hex that looks like an address) */
static float drive, sub_on, wind, duty = 0.5f, trem, trem_ph, formant = 0.5f, duck = 1.0f, wind_lp, lfo_ph;
static uint32_t chip;                    /* a duty param arrived lately: pulse waves (Chiptune Gremlin) */
static volatile float mouth;
static volatile uint32_t kicks, snares;
#define ECHO_N 8192u                     /* ~186 ms of misty echo */
static float echo[ECHO_N] PLAT_POOL;
static uint32_t echo_w;

PET_INLINE float noise(void)
{
    rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;
    return (float)(int32_t)rng * (1.0f / 2147483648.0f);
}
PET_INLINE float mtof(float n) { return 440.0f * fm_exp2f((n - 69.0f) * (1.0f / 12.0f)); }
PET_INLINE float blep(float t, float dt)  /* polyBLEP for the saw and the pulse */
{
    if (t < dt) { t /= dt; return t + t - t * t - 1.0f; }
    if (t > 1.0f - dt) { t = (t - 1.0f) / dt; return t * t + t + t + 1.0f; }
    return 0.0f;
}
PET_INLINE float saw(float ph, float dt) { return 2.0f * ph - 1.0f - blep(ph, dt); }
PET_INLINE float pulse(float ph, float dt, float w)
{
    float p2 = ph + 1.0f - w;
    if (p2 >= 1.0f) p2 -= 1.0f;
    return (ph < w ? 1.0f : -1.0f) + blep(ph, dt) - blep(p2, dt);
}

/* ---- your edits: a knob 0..127 <-> each value ---- */
typedef struct { uint8_t kind; float lo, hi; } knob_map_t;    /* kind 0 linear, 1 exponential, 2 the FM ratios */
static const float RATIOS[16] = {0.25f, 0.5f, 0.75f, 1.0f, 1.41f, 1.5f, 2.0f, 2.76f, 3.0f, 3.5f, 4.0f, 5.0f, 6.3f,
                                 7.0f, 8.0f, 11.0f};
static const knob_map_t KMAP_ENV[4] = {{1, 0.001f, 3.0f}, {1, 0.02f, 5.0f}, {0, 0.0f, 1.0f}, {1, 0.02f, 5.0f}};
static const knob_map_t KMAP_P[ENGINE_COUNT][4] = {
    {{2, 0, 0}, {0, 0.0f, 7.0f}, {1, 0.02f, 4.0f}, {0, 0.0f, 1.0f}},              /* Algor: ratio, index, its decay, feedback */
    {{1, 80.0f, 8000.0f}, {0, 0.0f, 0.95f}, {0, 0.0f, 5.0f}, {0, 0.0f, 1.0f}},  /* Bellows: cutoff, resonance, env, square */
    {{0, 0.0f, 2.99f}, {0, 0.0f, 1.5f}, {1, 0.05f, 8.0f}, {0, 0.0f, 1.0f}},     /* Spline: morph, scan depth, rate, vowel */
    {{0, 0.0f, 3.0f}, {0, 0.0f, 1.0f}, {1, 0.03f, 1.5f}, {0, 0.0f, 1.0f}},      /* Thump: drop, noise, decay, tone */
};
static const knob_map_t KMAP_VIB = {0, 0.0f, 0.6f}, KMAP_LEVEL = {1, 0.25f, 4.0f};   /* level: 64 = as made */
static const char *const KNOB_P_NAME[ENGINE_COUNT][4] = {
    {"FM RATIO", "BRIGHTNESS", "BRIGHT DECAY", "FEEDBACK"},
    {"CUTOFF", "RESONANCE", "FILTER ENV", "SQUARE MIX"},
    {"WAVE MORPH", "SCAN DEPTH", "SCAN RATE", "VOWEL"},
    {"PITCH DROP", "NOISE", "DRUM DECAY", "TONE"},
};
static const char *const KNOB_ENV_NAME[4] = {"ATTACK", "DECAY", "SUSTAIN", "RELEASE"};

static const knob_map_t *kmap(uint32_t e, uint32_t k)
{
    if (k < 4u) return &KMAP_ENV[k];
    if (k < 8u) return &KMAP_P[e % ENGINE_COUNT][k - 4u];
    return k == PV_K_VIBRATO ? &KMAP_VIB : &KMAP_LEVEL;
}
static float knob_value(const knob_map_t *m, uint32_t v)
{
    float x = (float)(v > 127u ? 127u : v) * (1.0f / 127.0f);
    if (m->kind == 2) return RATIOS[(uint32_t)(x * 15.0f + 0.5f)];
    if (m->kind == 1) return m->lo * fm_exp2f(x * fm_log2f(m->hi / m->lo));
    return m->lo + x * (m->hi - m->lo);
}
static uint32_t value_knob(const knob_map_t *m, float y)
{
    float x;
    uint32_t i, best = 0;
    if (m->kind == 2) {
        for (i = 1; i < 16u; i++) if (fm_fabsf(RATIOS[i] - y) < fm_fabsf(RATIOS[best] - y)) best = i;
        return (best * 127u + 7u) / 15u;
    }
    if (m->kind == 1) x = y <= m->lo ? 0.0f : fm_log2f(y / m->lo) / fm_log2f(m->hi / m->lo);
    else x = (y - m->lo) / (m->hi - m->lo);
    x = fm_clampf(x, 0.0f, 1.0f);
    return (uint32_t)(x * 127.0f + 0.5f);
}
static float *preset_field(preset_t *q, uint32_t k)
{
    switch (k) {
    case PV_K_ATTACK: return &q->env.a;
    case PV_K_DECAY: return &q->env.d;
    case PV_K_SUSTAIN: return &q->env.s;
    case PV_K_RELEASE: return &q->env.r;
    case PV_K_VIBRATO: return &q->vib;
    case PV_K_LEVEL: return &q->level;
    default: return &q->p[(k - PV_K_P0) & 3u];
    }
}
void pv_preset_set(uint32_t e, uint32_t p, uint32_t k, uint32_t v)
{
    if (e >= ENGINE_COUNT || p >= PV_PRESETS || k >= PV_K_COUNT) return;
    *preset_field(&PRESETS[e][p], k) = knob_value(kmap(e, k), v);
}
uint32_t pv_preset_knob(uint32_t e, uint32_t p, uint32_t k)
{
    if (e >= ENGINE_COUNT || p >= PV_PRESETS || k >= PV_K_COUNT) return 0;
    return value_knob(kmap(e, k), *preset_field(&PRESETS[e][p], k));
}
void pv_preset_revert(uint32_t e, uint32_t p)
{
    if (e >= ENGINE_COUNT || p >= PV_PRESETS) return;
    PRESETS[e][p] = PRESETS_DNA[e][p];
    PRESETS[e][p].level = 1.0f;
}
const char *pv_knob_name(uint32_t e, uint32_t k)
{
    if (k < 4u) return KNOB_ENV_NAME[k];
    if (k < 8u) return KNOB_P_NAME[e % ENGINE_COUNT][k - 4u];
    return k == PV_K_VIBRATO ? "VIBRATO" : "LEVEL";
}
void pv_mix_help(uint32_t on) { mixhelp = on ? 1u : 0u; }
static float talk_gain = 1.0f;
void pv_cue_level(uint32_t level) { static const float G[4] = {0.0f, 0.4f, 0.7f, 1.0f}; talk_gain = G[level & 3u]; }   /* their chatter: Cue Volume */

/* the mix's knobs: their values in the units you'd think in, and what the render uses */
static const knob_map_t MMAP[PV_M_COUNT] = {
    {0, 0.0f, 2.0f},      /* evener: 1 = meet halfway */
    {0, -30.0f, 0.0f},    /* threshold, dB */
    {1, 1.0f, 10.0f},     /* ratio */
    {1, 0.5f, 50.0f},     /* attack, ms */
    {1, 20.0f, 1000.0f},  /* release, ms */
    {0, 0.0f, 12.0f},     /* makeup, dB */
    {0, 0.0f, 1.0f},      /* soft top: how much of the highs it rounds off */
    {0, 0.0f, 2.0f},      /* FM ease: how fast FM brightness eases off going up (1 = an octave halves it) */
    {0, -12.0f, 0.0f},    /* limiter ceiling, dB */
    {1, 10.0f, 500.0f},   /* limiter release, ms */
};
static const float MIX_DEFAULT[PV_M_COUNT] = {1.0f, -9.0f, 3.0f, 5.7f, 150.0f, 1.9f, 0.65f, 1.0f, -0.9f, 57.0f};
static const char *const MIX_NAME[PV_M_COUNT] = {"EVENER", "COMP THRESH", "COMP RATIO", "COMP ATTACK",
                                                 "COMP RELEASE", "MAKEUP GAIN", "SOFT TOP", "FM EASE",
                                                 "LIMIT CEILING", "LIMIT RELEASE"};
static float mixv[PV_M_COUNT];
static float m_even = 1.0f, m_thr = 0.35f, m_iratio = 1.0f / 3.0f, m_att = 0.004f, m_rel = 0.00015f,
             m_makeup = 1.25f, m_air = 0.65f, m_fmease = 1.0f, m_ceil = 0.9f, m_lrel = 0.0004f;
static float db_amp(float db) { return fm_exp2f(db * (1.0f / 6.0206f)); }
static float ms_coef(float ms) { float c = 1.0f / (ms * 0.001f * sr + 1.0f); return c > 1.0f ? 1.0f : c; }
static void mix_derive(void)
{
    m_even = mixv[PV_M_EVENER];
    m_thr = db_amp(mixv[PV_M_THRESHOLD]);
    m_iratio = 1.0f / mixv[PV_M_RATIO];
    m_att = ms_coef(mixv[PV_M_ATTACK]);
    m_rel = ms_coef(mixv[PV_M_RELEASE]);
    m_makeup = db_amp(mixv[PV_M_MAKEUP]);
    m_air = mixv[PV_M_SOFT_TOP];
    m_fmease = mixv[PV_M_FM_EASE];
    m_ceil = db_amp(mixv[PV_M_CEILING]);
    m_lrel = ms_coef(mixv[PV_M_LIM_RELEASE]);
}
void pv_mix_set(uint32_t k, uint32_t v)
{
    if (k >= PV_M_COUNT) return;
    mixv[k] = knob_value(&MMAP[k], v);
    mix_derive();
}
uint32_t pv_mix_knob(uint32_t k) { return k < PV_M_COUNT ? value_knob(&MMAP[k], mixv[k]) : 0u; }
void pv_mix_revert(void)
{
    uint32_t k;
    for (k = 0; k < PV_M_COUNT; k++) mixv[k] = MIX_DEFAULT[k];
    mix_derive();
}
const char *pv_mix_name(uint32_t k) { return k < PV_M_COUNT ? MIX_NAME[k] : ""; }

/* ---- a knob's value in the units you'd think in, for the screen and a computer (main loop) ---- */
enum { U_S, U_PCT, U_X, U_NUM, U_HZ, U_DB, U_MS, U_RATIO, U_LEVEL };
static const uint8_t U_ENV[4] = {U_S, U_S, U_PCT, U_S};
static const uint8_t U_P[ENGINE_COUNT][4] = {{U_X, U_NUM, U_S, U_PCT}, {U_HZ, U_PCT, U_NUM, U_PCT},
                                              {U_NUM, U_NUM, U_HZ, U_PCT}, {U_NUM, U_PCT, U_S, U_PCT}};
static const uint8_t U_MIX[PV_M_COUNT] = {U_X, U_DB, U_RATIO, U_MS, U_MS, U_DB, U_PCT, U_NUM, U_DB, U_MS};
static char *put_s(char *t, const char *s) { while (*s) *t++ = *s++; *t = 0; return t; }
static char *put_fixed(char *t, float x, uint32_t places)   /* x with this many decimals (0 .. 2) */
{
    static const uint32_t P[3] = {1u, 10u, 100u};
    char b[12];
    int n = 0;
    uint32_t u;
    if (x < 0.0f) { *t++ = '-'; x = -x; }
    u = (uint32_t)(x * (float)P[places] + 0.5f);
    do {
        b[n++] = (char)('0' + u % 10u);
        u /= 10u;
        if ((uint32_t)n == places) b[n++] = '.';
    } while ((u || (uint32_t)n <= (places ? places + 1u : 0u)) && n < 11);
    while (n) *t++ = b[--n];
    *t = 0;
    return t;
}
static void unit_text(uint32_t u, float y, char *t)          /* t: 16 bytes */
{
    switch (u) {
    case U_S: if (y < 1.0f) put_s(put_fixed(t, y * 1000.0f, 0), " ms"); else put_s(put_fixed(t, y, 2), " s"); break;
    case U_MS: put_s(put_fixed(t, y, y < 10.0f ? 1u : 0u), " ms"); break;
    case U_PCT: put_s(put_fixed(t, y * 100.0f, 0), "%"); break;
    case U_X: put_fixed(put_s(t, "x"), y, 2); break;
    case U_HZ: put_s(put_fixed(t, y, y < 100.0f ? 2u : 0u), " Hz"); break;
    case U_DB: put_s(put_fixed(y > 0.05f ? put_s(t, "+") : t, y, 1), " dB"); break;
    case U_RATIO: put_s(put_fixed(t, y, 1), ":1"); break;
    case U_LEVEL: { float db = 6.0206f * fm_log2f(y); put_s(put_fixed(db > 0.05f ? put_s(t, "+") : t, db, 1), " dB"); break; }
    default: put_fixed(t, y, 2); break;
    }
}
void pv_knob_text(uint32_t e, uint32_t k, uint32_t v, char *t)
{
    const uint32_t u = k < 4u ? U_ENV[k] : k < 8u ? U_P[e % ENGINE_COUNT][k - 4u] : k == PV_K_VIBRATO ? U_NUM : U_LEVEL;
    t[0] = 0;
    if (k >= PV_K_COUNT) return;
    unit_text(u, knob_value(kmap(e, k), v), t);
    if (k == PV_K_VIBRATO) { while (*t) t++; put_s(t, " st"); }   /* (semitones) */
}
void pv_mix_text(uint32_t k, uint32_t v, char *t)
{
    t[0] = 0;
    if (k < PV_M_COUNT) unit_text(U_MIX[k], knob_value(&MMAP[k], v), t);
}

void pv_init(float rate)
{
    uint32_t i;
    sr = rate;
    isr = 1.0f / rate;
    for (i = 0; i < PV_VOICES; i++) v[i].stage = 4;
    for (i = 0; i < ECHO_N; i++) echo[i] = 0.0f;
    for (i = 0; i < ENGINE_COUNT * PV_PRESETS; i++) pv_preset_revert(i / PV_PRESETS, i % PV_PRESETS);
    pv_mix_revert();
    PET_FAR(pv_species)(ENGINE_ALGOR_FM, 0);
}

PET_RAM_FUNC void pv_species(uint32_t e, uint32_t p)
{
    eng = e < ENGINE_COUNT ? e : 0;
    pre = p < PV_PRESETS ? p : 0;
    P = &PRESETS[eng][pre];
}

PET_RAM_FUNC void pv_visitor(uint32_t e) { vis_eng = e < ENGINE_COUNT ? e : 0xFFu; }

PET_RAM_FUNC void pv_player(uint32_t src) { player_src = src; }

const char *pv_instrument_name(uint32_t i) { return INSTRUMENTS[i % PV_INSTRUMENTS].name; }

const char *pv_preset_name(uint32_t e, uint32_t p)
{
    return PRESETS[e % ENGINE_COUNT][p % PV_PRESETS].name;
}

PET_RAM_FUNC void pv_note_on(uint32_t lane, uint32_t note, uint32_t vel)
{
    uint32_t i, best = 0, best_age = 0xFFFFFFFFu;
    voice_t *o;
    uint32_t e = (lane == PV_LANE_HARMONY && vis_eng != 0xFFu) ? vis_eng : eng;
    if (e == ENGINE_THUMP_DRUM && lane != PV_LANE_PLAYER && lane != PV_LANE_MELODY && lane != PV_LANE_BIRD) {
        /* Thump has no indoor voice: harmony and bass become drum hits */
        pv_drum(lane == PV_LANE_BASS ? 36u : 37u, vel);
        return;
    }
    for (i = 0; i < vmax; i++) {         /* a free voice, else the one released longest ago, else the oldest */
        uint32_t a = v[i].stage == 4 ? 0u : v[i].stage == 3 ? v[i].age >> 1 : v[i].age;
        if (v[i].stage == 4) { best = i; break; }
        if (a < best_age) { best_age = a; best = i; }
    }
    o = &v[best];
    o->on = 1; o->held = 1; o->lane = (uint8_t)lane; o->note = (uint8_t)note;
    o->eng = (uint8_t)e;
    o->P = e == eng ? P : &PRESETS[e][0];
    o->clean = 0;
    if (lane == PV_LANE_BIRD) {          /* a bird: Spline's whistle, never the pet's mouth or your speaker */
        o->eng = ENGINE_SPLINE_WT;
        o->P = &PRESETS[ENGINE_SPLINE_WT][3];
        o->clean = 2;
    } else if (lane == PV_LANE_PLAYER && player_src != PV_SRC_ITS_VOICE) {   /* your own instrument, or another species' */
        if (player_src & 0x80u) {
            o->eng = (uint8_t)((player_src >> 2) & 3u);
            o->P = &PRESETS[o->eng][player_src & 3u];
        } else {
            o->P = &INSTRUMENTS[player_src % PV_INSTRUMENTS];
            o->eng = o->P->engine;
        }
        o->clean = 1;
    }
    o->vel = (float)vel * (1.0f / 127.0f);
    o->inc = mtof((float)note) * isr;
    o->ph = o->ph2 = o->fb = 0.0f;
    o->t = 0.0f;
    o->stage = 0;
    o->idx = 1.0f;
    o->age = ++age;
    if (o->env > 0.3f) o->env = 0.3f;    /* a stolen voice restarts softly, without a click */
}

PET_RAM_FUNC void pv_note_off(uint32_t lane, uint32_t note)
{
    uint32_t i;
    for (i = 0; i < PV_VOICES; i++)
        if (v[i].held && v[i].lane == lane && v[i].note == note) {
            v[i].held = 0;
            if (v[i].stage < 3) v[i].stage = 3;
        }
}

PET_RAM_FUNC void pv_drum(uint32_t note, uint32_t vel)
{
    uint32_t i, k, slot = 0xFFu;
    float t_max = -1.0f;
    switch (note) {
    case 36: k = 0; kicks++; break;
    case 38: k = 1; snares++; break;
    case 42: k = 2; break;
    case 46: k = 3; break;
    case 37: k = 4; break;
    case 51: k = 5; break;
    case 39: k = 6; snares++; break;
    default: k = 4; break;
    }
    for (i = 0; i < 6u && slot == 0xFFu; i++)   /* the same drum chokes itself */
        if (dr[i].on && dr[i].kind == k) slot = i;
    for (i = 0; i < 6u && slot == 0xFFu; i++)   /* else a free one */
        if (!dr[i].on) slot = i;
    if (slot == 0xFFu)                          /* else the oldest */
        for (i = 0; i < 6u; i++)
            if (dr[i].t > t_max) { slot = i; t_max = dr[i].t; }
    dr[slot].on = 1; dr[slot].kind = (uint8_t)k; dr[slot].t = 0.0f; dr[slot].ph = 0.0f;
    dr[slot].vel = (float)vel * (1.0f / 127.0f);
}

PET_RAM_FUNC void pv_param(uint32_t id, int32_t val)
{
    switch (id) {
    case PET_PARAM_DRIVE: drive = (float)val; break;
    case PET_PARAM_SUB_OCT: sub_on = (float)val; break;
    case PET_PARAM_DUCK: duck = 1.0f - 0.006f * (float)val; break;     /* 100 -> 0.4, recovers in the render */
    case PET_PARAM_FORMANT: formant = (float)val * (1.0f / 1023.0f); break;
    case PET_PARAM_DUTY: duty = val == 0 ? 0.125f : val == 1 ? 0.25f : 0.5f; chip = 44100u; break;
    case PET_PARAM_TREMOLO: trem = (float)val * (1.0f / 127.0f); break;
    case PET_PARAM_WIND: wind = (float)val * (1.0f / 127.0f); break;
    default: break;
    }
}

PET_RAM_FUNC void pv_rain(uint32_t level) { rain = (float)level * (1.0f / 127.0f); }
PET_RAM_FUNC void pv_echo(uint32_t level) { echo_amt = (float)level * (0.4f / 127.0f); echo_fb = 0.15f + (float)level * (0.4f / 127.0f); }
PET_RAM_FUNC void pv_player_tone(uint32_t level) { ptone = (float)level * (1.0f / 127.0f); }

PET_INLINE uint32_t talk_rnd(talker_t *k) { k->seed ^= k->seed << 13; k->seed ^= k->seed >> 17; k->seed ^= k->seed << 5; return k->seed; }

PET_RAM_FUNC static void talk_syllable(talker_t *k)   /* the next syllable: its vowel, its length, its pitch on the contour */
{
    const float *vw = VOWELS[talk_rnd(k) % 5u];
    float pos = k->nsyl > 1u ? (float)k->syl / (float)(k->nsyl - 1u) : 0.0f, p;
    uint32_t i;
    for (i = 0; i < 3u; i++) k->ft[i] = vw[i] * k->shift;
    k->len = (k->species == ENGINE_THUMP_DRUM ? 0.07f : 0.09f) + (float)(talk_rnd(k) % 80u) * 0.001f;
    switch (k->contour) {
    case PV_SAY_QUESTION: p = 1.0f + (k->syl + 1u == k->nsyl ? 0.35f : 0.0f) - 0.05f * pos; k->len *= k->syl + 1u == k->nsyl ? 1.6f : 1.0f; break;
    case PV_SAY_EXCITED: p = 1.25f + ((k->syl & 1u) ? 0.12f : -0.05f); k->len *= 0.8f; break;
    case PV_SAY_GRUMBLE: p = 0.8f - 0.1f * pos; k->len *= 1.3f; break;
    default: p = 1.08f - 0.2f * pos; break;
    }
    k->pitch = k->f0 * p * (0.96f + (float)(talk_rnd(k) % 9u) * 0.01f);
    k->t = 0.0f;
}

PET_RAM_FUNC void pv_talk(uint32_t who, uint32_t species, uint32_t syllables, uint32_t contour, int32_t semis)
{
    float up = fm_exp2f((float)semis * (1.0f / 12.0f));   /* higher or lower: the pitch, and half as much the vowels */
    talker_t *k = &talk[who & 1u];
    uint32_t i;
    k->species = (uint8_t)(species % ENGINE_COUNT);
    k->nsyl = (uint8_t)(syllables < 1u ? 1u : syllables > 8u ? 8u : syllables);
    k->syl = 0;
    k->contour = (uint8_t)contour;
    k->f0 = TALK_PITCH[k->species] * (who ? 0.92f : 1.0f) * up;
    k->shift = TALK_SHIFT[k->species] * (1.0f + (up - 1.0f) * 0.5f);
    k->seed = rng ^ (0x9E37u * (who + 1u)) ^ (syllables << 8);
    if (!k->seed) k->seed = 1u;
    if (!k->on) for (i = 0; i < 3u; i++) { k->lp[i] = k->bp[i] = 0.0f; k->fc[i] = VOWELS[0][i] * k->shift; }
    talk_syllable(k);
    k->on = 1;
}

int pv_talking(uint32_t who) { return talk[who & 1u].on; }

PET_INLINE float talk_sample(talker_t *k)
{
    float s = 0.0f, src, a, out = 0.0f, e;
    uint32_t i;
    if (!k->on) return 0.0f;
    if ((k->n++ & 15u) == 0u)            /* the formants glide toward the vowel; their filters, every 16 samples */
        for (i = 0; i < 3u; i++) {
            k->fc[i] += (k->ft[i] - k->fc[i]) * 0.25f;
            k->k[i] = 2.0f * fm_sinf(3.14159265f * fm_clampf(k->fc[i] * isr, 0.0f, 0.22f));
        }
    k->ph += k->pitch * isr * (1.0f + 0.01f * fm_sinf(TWO_PI * 5.0f * k->t));
    if (k->ph >= 1.0f) k->ph -= 1.0f;
    src = saw(k->ph, k->pitch * isr) * 0.6f + noise() * 0.06f;   /* a buzzy glottis, a little breath */
    if (k->t < 0.018f && (k->syl & 1u || k->species == ENGINE_THUMP_DRUM))   /* a consonant: a burst of noise */
        src = noise() * (k->species == ENGINE_THUMP_DRUM ? 1.0f : 0.5f);
    for (i = 0; i < 3u; i++) {           /* three resonances: the vowel */
        float hp = src - k->lp[i] - 0.12f * k->bp[i];
        k->bp[i] += k->k[i] * hp;
        k->lp[i] += k->k[i] * k->bp[i];
        k->bp[i] = fm_flush(k->bp[i]);
        k->lp[i] = fm_flush(k->lp[i]);
        out += k->bp[i] * (i == 0u ? 1.0f : i == 1u ? 0.6f : 0.25f);
    }
    a = k->t < 0.012f ? k->t / 0.012f : 1.0f;                              /* the syllable's shape */
    e = k->len - k->t;
    if (e < 0.03f) a *= e > 0.0f ? e / 0.03f : 0.0f;
    k->env = a;
    s = out * a * 0.12f;
    k->t += isr;
    if (k->t >= k->len + 0.035f) {       /* a breath, then the next syllable, or the end */
        if (++k->syl >= k->nsyl) k->on = 0;
        else talk_syllable(k);
    }
    return s;
}

uint32_t pv_held(uint32_t lane)
{
    uint32_t i, n = 0;
    for (i = 0; i < PV_VOICES; i++) n += v[i].held && v[i].lane == lane && v[i].stage < 3;
    return n;
}

PET_RAM_FUNC void pv_lane_off(uint32_t lane)
{
    uint32_t i;
    for (i = 0; i < PV_VOICES; i++)
        if (v[i].held && v[i].lane == lane) { v[i].held = 0; if (v[i].stage < 3) v[i].stage = 3; }
}

PET_RAM_FUNC void pv_all_off(void)
{
    uint32_t i;
    for (i = 0; i < PV_VOICES; i++) { v[i].held = 0; if (v[i].stage < 3) v[i].stage = 3; }
}

/* one melodic voice's sample, by species */
PET_INLINE float voice_sample(voice_t *o)
{
    const float *p = o->P->p;
    uint32_t veng = o->eng;
    float dt = o->inc, s, fmt = o->clean ? ptone : formant;
    if (o->P->vib > 0.0f) {              /* vibrato at 5.5 Hz, fading in over half a second */
        float depth = o->P->vib * fm_clampf(o->t * 2.0f, 0.0f, 1.0f);
        dt *= 1.0f + 0.0578f * depth * fm_sinf(TWO_PI * 5.5f * o->t);
    }
    if (chip && !o->clean) {             /* the Chiptune Gremlin: a bare pulse whatever the species */
        s = pulse(o->ph, dt, duty) * 0.7f;
    } else if (veng == ENGINE_ALGOR_FM) {
        float idx = (p[1] * fm_exp2f(-o->t / (p[2] + 1e-3f)) + 0.3f) * (o->clean ? 0.4f + 1.2f * ptone : 1.0f);
        if (mixhelp && o->note > 64u)    /* up high, FM gets glassy-harsh: the brightness eases off an octave at a time */
            idx *= 1.0f / (1.0f + (float)(o->note - 64u) * (m_fmease * (1.0f / 24.0f)));
        float m = fm_sinf(TWO_PI * o->ph2 + p[3] * o->fb);
        o->fb = m;
        s = fm_sinf(TWO_PI * o->ph + idx * m);
        o->ph2 += dt * p[0];
        if (o->ph2 >= 1.0f) o->ph2 -= 1.0f;
    } else if (veng == ENGINE_BELLOWS_VA) {
        float x = (1.0f - p[3]) * saw(o->ph, dt) + p[3] * pulse(o->ph, dt, 0.5f);
        float fc = p[0] * fm_exp2f(p[2] * o->env * o->vel) * (0.6f + 0.8f * fmt);
        float f = 2.0f * fm_sinf(3.14159265f * fm_clampf(fc * isr, 0.0f, 0.24f));
        float q = 1.9f - 1.8f * p[1];
        float hp = x - o->lp - q * o->bp;
        o->bp += f * hp;
        o->lp += f * o->bp;
        o->bp = fm_flush(o->bp);
        o->lp = fm_flush(o->lp);
        s = o->lp;
    } else if (veng == ENGINE_SPLINE_WT) {
        /* morph sine -> triangle -> saw -> pulse, scanned by an LFO: Spline's jittery wavetable */
        float pos = fm_clampf(p[0] + p[1] * fm_sinf(TWO_PI * lfo_ph * p[2]) + 0.6f * (fmt - 0.5f), 0.0f, 2.99f);
        float a = fm_sinf(TWO_PI * o->ph), b = 4.0f * fm_fabsf(o->ph - 0.5f) - 1.0f, c = saw(o->ph, dt),
              d = pulse(o->ph, dt, 0.3f), w0, w1, fr;
        uint32_t k = (uint32_t)pos;
        fr = pos - (float)k;
        w0 = k == 0 ? a : k == 1 ? b : c;
        w1 = k == 0 ? b : k == 1 ? c : d;
        s = w0 + (w1 - w0) * fr;
        if (p[3] > 0.0f) {               /* a vowel: a resonant band on the wave */
            float fc = 500.0f + 1800.0f * fmt, f = 2.0f * fm_sinf(3.14159265f * fc * isr);
            float hp = s - o->lp - 0.3f * o->bp;
            o->bp += f * hp; o->lp += f * o->bp;
            o->bp = fm_flush(o->bp); o->lp = fm_flush(o->lp);
            s = s * (1.0f - p[3]) + o->bp * p[3] * 1.5f;
        }
    } else {                             /* Thump's keys: tuned membranes */
        float f = fm_exp2f(p[0] * fm_exp2f(-o->t * 30.0f));
        s = fm_sinf(TWO_PI * o->ph) * (1.0f - p[1]) + noise() * p[1] * fm_exp2f(-o->t * 40.0f);
        o->ph += dt * (f - 1.0f);
        if (o->ph >= 1.0f) o->ph -= 1.0f;
        if (o->t > p[2] && o->stage < 3) o->stage = 3;
    }
    o->ph += dt;
    if (o->ph >= 1.0f) o->ph -= 1.0f;
    return s;
}

PET_INLINE float env_step(voice_t *o, const adsr_t *e)
{
    uint32_t veng = o->eng;
    switch (o->stage) {
    case 0:
        o->env += isr / (e->a + 1e-4f);
        if (o->env >= 1.0f) { o->env = 1.0f; o->stage = 1; }
        break;
    case 1:
        o->env += (e->s - o->env) * (isr * 5.0f / (e->d + 1e-3f));
        if (o->env - e->s < 0.001f) o->stage = 2;
        if (veng == ENGINE_THUMP_DRUM && o->env < 0.002f) o->stage = 4;
        break;
    case 2:
        if (e->s < 0.001f) o->stage = 3;
        break;
    case 3:
        o->env -= o->env * (isr * 5.0f / (e->r + 1e-3f));
        if (o->env < 0.0005f) { o->env = 0.0f; o->stage = 4; o->on = 0; }
        break;
    default: break;
    }
    return o->env;
}

PET_INLINE float drum_sample(drum_t *d)
{
    float t = d->t, s = 0.0f, a;
    switch (d->kind) {
    case 0:                              /* kick: a sine falling 150 -> 45 Hz */
        d->ph += (45.0f + 105.0f * fm_exp2f(-t * 40.0f)) * isr;
        a = fm_exp2f(-t * 9.0f);
        s = fm_sinf(TWO_PI * d->ph) * a * 1.2f;
        if (t > 0.6f) d->on = 0;
        break;
    case 1: case 6:                      /* snare: noise and a 190 Hz body; the chip's is noise alone */
        d->ph += 190.0f * isr;
        a = fm_exp2f(-t * (d->kind == 6 ? 30.0f : 22.0f));
        s = (noise() * 0.7f + (d->kind == 1 ? 0.5f * fm_sinf(TWO_PI * d->ph) : 0.0f)) * a;
        if (t > 0.3f) d->on = 0;
        break;
    case 2: case 3: case 5: {            /* hats and ride: high-passed noise */
        float n = noise(), h = n - d->hp;
        d->hp += 0.25f * (n - d->hp);
        a = fm_exp2f(-t * (d->kind == 2 ? 70.0f : d->kind == 3 ? 12.0f : 6.0f));
        s = h * a * (d->kind == 5 ? 0.35f : 0.5f);
        if (t > (d->kind == 2 ? 0.12f : 0.9f)) d->on = 0;
        break;
    }
    default:                             /* rim: a short wooden click */
        d->ph += 1700.0f * isr;
        s = fm_sinf(TWO_PI * d->ph) * fm_exp2f(-t * 90.0f) * 0.7f;
        if (t > 0.08f) d->on = 0;
        break;
    }
    if (d->ph >= 1.0f) d->ph -= 1.0f;
    d->t += isr;
    return s * d->vel;
}

PET_RAM_FUNC void pv_quality(uint32_t level)
{
    uint32_t i;
    shed = level > 2u ? 2u : level;
    vmax = shed == 0u ? PV_VOICES : shed == 1u ? (PV_VOICES > 6u ? 6u : PV_VOICES) : (PV_VOICES > 4u ? 4u : PV_VOICES);
    for (i = vmax; i < PV_VOICES; i++)   /* the voices above the cap: let go (they fade, then cost nothing) */
        if (v[i].stage < 3) { v[i].held = 0; v[i].stage = 3; }
}
PET_RAM_FUNC uint32_t pv_busy(void)
{
    uint32_t i, n = 0;
    for (i = 0; i < PV_VOICES; i++) n += v[i].stage != 4;
    return n;
}

PET_RAM_FUNC void pv_render(float *l, float *r, uint32_t n)
{
    /* tiny leftovers of decaying filters and followers: to zero (denormal floats can be very slow) */
    if (fm_fabsf(lvl_pet) < 1e-12f) lvl_pet = 0.0f;
    if (fm_fabsf(lvl_you) < 1e-12f) lvl_you = 0.0f;
    if (fm_fabsf(comp_env) < 1e-12f) comp_env = 0.0f;
    if (fm_fabsf(air_l) < 1e-12f) air_l = 0.0f;
    if (fm_fabsf(air_r) < 1e-12f) air_r = 0.0f;
    if (fm_fabsf(dc_l) < 1e-12f) dc_l = 0.0f;
    if (fm_fabsf(dc_r) < 1e-12f) dc_r = 0.0f;
    if (fm_fabsf(dcx_l) < 1e-12f) dcx_l = 0.0f;
    if (fm_fabsf(dcx_r) < 1e-12f) dcx_r = 0.0f;
    uint32_t i, k;
    float peak = 0.0f, ppeak = 0.0f, vpeak = 0.0f, g_drive = 1.0f + drive * drive * 2.5f;
    if (chip) chip = chip > n ? chip - n : 0;
    for (i = 0; i < n; i++) {
        float s = 0.0f, mine = 0.0f, dsum = 0.0f, e, out, outl;
        for (k = 0; k < PV_VOICES; k++) {
            voice_t *o = &v[k];
            float x;
            if (o->stage == 4) continue;
            if (o->held && o->t > 20.0f && o->lane != PV_LANE_PLAYER && o->lane != PV_LANE_HARMONY && o->stage < 3)
                o->stage = 3;            /* a safety net: none of its own notes is held past 20 s */
            e = env_step(o, &o->P->env);
            x = voice_sample(o) * e * o->vel * (o->P->level > 0.0f ? o->P->level : 1.0f);
            o->t += isr;
            if (o->clean == 2) { s += x * 0.5f; continue; }   /* the bird: by the window, apart from both */
            if (o->clean) {              /* yours: apart from the pet, a little to the left */
                mine += x * 0.7f;
                if (e * o->vel > ppeak) ppeak = e * o->vel;
                continue;
            }
            s += x * (o->lane == PV_LANE_HARMONY ? 0.55f : 0.8f);
            if (o->lane == PV_LANE_HARMONY && vis_eng != 0xFFu && e * o->vel > vpeak) vpeak = e * o->vel;   /* the friend sings */
            if (o->lane == PV_LANE_PLAYER && e * o->vel > ppeak) ppeak = e * o->vel;   /* you, playing its voice */
            if (o->lane != PV_LANE_HARMONY && e * o->vel > peak) peak = e * o->vel;
        }
        for (k = 0; k < 6u; k++)
            if (dr[k].on) dsum += drum_sample(&dr[k]);
        if (talk[0].on) { float x = talk_sample(&talk[0]) * talk_gain; s += x; if (talk[0].env * 0.8f > peak) peak = talk[0].env * 0.8f; }
        if (talk[1].on) { float x = talk_sample(&talk[1]) * talk_gain; s += x * 0.85f; if (talk[1].env * 0.8f > vpeak) vpeak = talk[1].env * 0.8f; }
        if (trem > 0.0f)                 /* the crooner's tremolo, 6 Hz */
            s *= 1.0f - trem * 0.5f * (1.0f + fm_sinf(TWO_PI * trem_ph));
        trem_ph += 6.0f * isr;
        if (trem_ph >= 1.0f) trem_ph -= 1.0f;
        lfo_ph += isr;
        if (lfo_ph >= 1000.0f) lfo_ph -= 1000.0f;
        s *= duck;
        duck += (1.0f - duck) * 0.0004f;
        if (mixhelp && shed < 2u) {   /* even: the pet and your instrument meet in the middle, neither on top (up to 4 dB each way) */
            lvl_pet += (s * s - lvl_pet) * 0.0001f;
            lvl_you += (mine * mine - lvl_you) * 0.0001f;
            if ((i & 31u) == 0u) {
                float gp = 1.0f, gy = 1.0f;
                if (lvl_pet > 1e-5f && lvl_you > 1e-5f) {          /* both playing: each toward the other */
                    float r = fm_log2f(lvl_you / lvl_pet) * 0.25f * m_even;   /* halfway, in amplitude */
                    r = fm_clampf(r, -0.66f * m_even, 0.66f * m_even);
                    gp = fm_exp2f(r);
                    gy = fm_exp2f(-r);
                }
                bal_pet += (gp - bal_pet) * 0.01f;
                bal_you += (gy - bal_you) * 0.01f;
            }
            s *= bal_pet;
            mine *= bal_you;
        }
        out = s * 0.6f + dsum * 0.35f;
        if (drive > 0.0f)                /* Sickness: grunge -> thrash -> overlord fuzz */
            out = fm_tanhf(out * g_drive) * (0.9f / (0.6f + 0.1f * drive));
        if (rain > 0.0f) {               /* rain on the roof: a soft hiss, and drops here and there */
            rain_lp += 0.08f * (noise() - rain_lp);
            if ((rng & 0x3FFu) == 7u) drop = 0.5f + 0.5f * noise();
            drop *= 0.996f;
            out += (rain_lp * 0.25f + drop * noise() * 0.3f) * rain;
        }
        if (wind > 0.0f) {               /* cold wind in the midnight pines */
            wind_lp += 0.02f * (noise() - wind_lp);
            out += wind_lp * wind * 0.6f;
        }
        outl = out + mine * 0.6f;        /* your instrument: left 0.6, right 0.36 */
        out += mine * 0.36f;
        {                                /* a little misty echo, on everything */
            uint32_t rd = (echo_w + 1u) & (ECHO_N - 1u);
            float e2 = echo[rd];
            echo[echo_w] = fm_flush((out + outl) * 0.5f + e2 * echo_fb);
            echo_w = rd;
            out += e2 * echo_amt;
            outl += e2 * echo_amt;
        }
        {                                /* the master bus */
            float xl = outl, xr = out, pk, g;
            dc_l = xl - dcx_l + 0.9995f * dc_l; dcx_l = xl; xl = dc_l;   /* no DC */
            dc_r = xr - dcx_r + 0.9995f * dc_r; dcx_r = xr; xr = dc_r;
            if (mixhelp && shed < 2u) {
                /* a soft top end: a little of the highs rounded off (the FM's glassy edge, the drive's fizz) */
                air_l += 0.55f * (xl - air_l); air_r += 0.55f * (xr - air_r);
                xl += m_air * (air_l - xl); xr += m_air * (air_r - xr);
                /* a gentle compressor, both sides together: above -9 dB, 3 to 1; fast in, slow out */
                pk = fm_fabsf(xl) > fm_fabsf(xr) ? fm_fabsf(xl) : fm_fabsf(xr);
                comp_env += (pk - comp_env) * (pk > comp_env ? m_att : m_rel);
                g = comp_env > m_thr ? (m_thr + (comp_env - m_thr) * m_iratio) / comp_env : 1.0f;
                comp_g += (g - comp_g) * 0.002f;
                xl *= comp_g * m_makeup; xr *= comp_g * m_makeup;
            }
            /* the limiter, always: nothing past 0.9; it pulls down at once and lets go over ~60 ms */
            pk = fm_fabsf(xl) > fm_fabsf(xr) ? fm_fabsf(xl) : fm_fabsf(xr);
            if (pk * lim_g > m_ceil) lim_g = m_ceil / pk;
            else lim_g += (1.0f - lim_g) * m_lrel;
            l[i] = fm_clampf(xl * lim_g, -1.0f, 1.0f);
            r[i] = fm_clampf(xr * lim_g, -1.0f, 1.0f);
        }
        if (fm_fabsf(dsum) > peak && eng == ENGINE_THUMP_DRUM) peak = fm_fabsf(dsum);
    }
    (void)sub_on;
    mouth += ((peak > 1.0f ? 1.0f : peak) - mouth) * 0.5f;
    player_level += ((ppeak > 1.0f ? 1.0f : ppeak) - player_level) * 0.5f;
    vis_mouth += ((vpeak > 1.0f ? 1.0f : vpeak) - vis_mouth) * 0.5f;
}

float pv_mouth(void) { return mouth; }
float pv_player_level(void) { return player_level; }
float pv_vis_mouth(void) { return vis_mouth; }
uint32_t pv_kicks(void) { return kicks; }
uint32_t pv_snares(void) { return snares; }
