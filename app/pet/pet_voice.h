/* SPDX-License-Identifier: MPL-2.0 */
/* pet_voice: the creature's voice. Four species engines (Algor FM, Bellows VA, Spline wavetable, Thump drums),
 * a drum kit any species can use when Thump visits, and the "Sickness" overlay (drive, sub-octave, wind).
 * Portable C99, float, no allocation; everything runs in the audio interrupt (app_render), so the main loop
 * talks to it only through app.c's key queue. */
#pragma once
#include <stdint.h>

#define PV_VOICES 8                      /* melodic voices, shared by the pet and the player */
#define PV_PRESETS 4                     /* starter "Preset DNA" per species */
#define PV_INSTRUMENTS 7                 /* your own instruments (the player's lane), apart from the pets' voices */

/* what your keys play (pv_player): one of your instruments, the pet's own voice (its mouth sings what you play), or
 * another species' Preset DNA (unlocked by raising one) */
#define PV_SRC_ITS_VOICE 0xFFu
#define PV_SRC_SPECIES(e, p) (0x80u | (uint32_t)(e) << 2 | (uint32_t)(p))

enum { PV_LANE_MELODY, PV_LANE_HARMONY, PV_LANE_BASS, PV_LANE_DRUM, PV_LANE_PLAYER, PV_LANE_BIRD };   /* BIRD: a visitor
                                                                                           * on the sill, whistling */

void pv_init(float sample_rate);
void pv_species(uint32_t engine, uint32_t preset);   /* SynthEngineType, 0..PV_PRESETS-1 */
void pv_visitor(uint32_t engine);                    /* a friend's timbre on HARMONY; ENGINE_COUNT: none */
void pv_player(uint32_t src);                        /* 0..PV_INSTRUMENTS-1, PV_SRC_ITS_VOICE, PV_SRC_SPECIES */
const char *pv_instrument_name(uint32_t i);
const char *pv_preset_name(uint32_t engine, uint32_t preset);
void pv_note_on(uint32_t lane, uint32_t note, uint32_t vel);
void pv_note_off(uint32_t lane, uint32_t note);
void pv_drum(uint32_t note, uint32_t vel);           /* GM numbers: 36 kick, 38 snare, 42 hat ... */
void pv_param(uint32_t id, int32_t value);           /* PetSeqParam */
void pv_all_off(void);
void pv_lane_off(uint32_t lane);
uint32_t pv_held(uint32_t lane);                   /* how many notes are held on a lane (the tests) */                     /* every note held on one lane: let go */
void pv_rain(uint32_t level);                        /* 0..127: rain on the roof (a random event) */
/* talk: a formant voice says a little phrase of nonsense syllables. who: 0 the pet, 1 its friend; species picks the
 * voice (pitch, vowel size, consonants); contour: PV_SAY_* */
enum { PV_SAY_STATEMENT, PV_SAY_QUESTION, PV_SAY_EXCITED, PV_SAY_GRUMBLE };
void pv_talk(uint32_t who, uint32_t species, uint32_t syllables, uint32_t contour, int32_t semis);   /* semis: its voice, -6..+6 */
void pv_echo(uint32_t level);                        /* 0..127: the misty echo's amount (K3) */
void pv_player_tone(uint32_t level);                 /* 0..127: your instrument, darker .. brighter (K4) */
void pv_render(float *l, float *r, uint32_t n);      /* writes n frames, about -1..1 */

/* Your sound edits (SEL + GLO): each species' Preset DNA, knob by knob. A knob is 0..127; pv_preset_knob gives the
 * one that matches the preset now (its own value, until you change it). Revert: its own again. */
enum { PV_K_ATTACK, PV_K_DECAY, PV_K_SUSTAIN, PV_K_RELEASE, PV_K_P0, PV_K_P1, PV_K_P2, PV_K_P3, PV_K_VIBRATO,
       PV_K_LEVEL, PV_K_COUNT };
void pv_preset_set(uint32_t engine, uint32_t preset, uint32_t knob, uint32_t value);
uint32_t pv_preset_knob(uint32_t engine, uint32_t preset, uint32_t knob);
void pv_preset_revert(uint32_t engine, uint32_t preset);
const char *pv_knob_name(uint32_t engine, uint32_t knob);
/* the mix helper: a gentle bus compressor, FM brightness that eases off up high, a soft top end, and the pet a
 * little quieter while you play. (A limiter is always on.) */
void pv_mix_help(uint32_t on);
void pv_cue_level(uint32_t level);   /* 0 off .. 3 full: the chatter (and, in the app, the UI's chimes and taps) */
/* Shedding load (from the render, when its blocks run late): 0 full; 1 six voices; 2 four voices and the mix helper
 * bypassed (the limiter stays). pv_busy: the voices sounding (0: silence, when quality may come back). */
void pv_quality(uint32_t level);
uint32_t pv_busy(void);
/* The mix's own knobs (in your sounds, after the sixteen presets): 0..127 each, like a preset's; Revert: as made.
 * The limiter's two are on whether the helper is or not. */
enum { PV_M_EVENER, PV_M_THRESHOLD, PV_M_RATIO, PV_M_ATTACK, PV_M_RELEASE, PV_M_MAKEUP, PV_M_SOFT_TOP, PV_M_FM_EASE,
       PV_M_CEILING, PV_M_LIM_RELEASE, PV_M_COUNT };
void pv_mix_set(uint32_t knob, uint32_t value);
uint32_t pv_mix_knob(uint32_t knob);
void pv_mix_revert(void);
const char *pv_mix_name(uint32_t knob);
void pv_knob_text(uint32_t engine, uint32_t knob, uint32_t value, char *t);   /* "120 ms", "2.4 kHz", "+3.0 dB" (t: 16) */
void pv_mix_text(uint32_t knob, uint32_t value, char *t);

/* for the screen: read by the main loop, written by the render */
float pv_mouth(void);                    /* 0..1: the loudest of the pet's own voices (the singing-O); yours only
                                          * when your keys play its voice */
float pv_player_level(void);             /* 0..1: how loud your keys are now (the corner speaker) */
float pv_vis_mouth(void);                /* 0..1: the visiting friend's mouth (its harmony, its talk) */
int pv_talking(uint32_t who);            /* 1: still saying something */
uint32_t pv_kicks(void);                 /* kicks so far: a change squashes the creature */
uint32_t pv_snares(void);                /* snares so far: Thump's fur spikes */
