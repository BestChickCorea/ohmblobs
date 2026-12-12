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
void pv_rain(uint32_t level);                        /* 0..127: rain on the roof (a random event) */
void pv_render(float *l, float *r, uint32_t n);      /* writes n frames, about -1..1 */

/* for the screen: read by the main loop, written by the render */
float pv_mouth(void);                    /* 0..1: the loudest of the pet's own voices (the singing-O); yours only
                                          * when your keys play its voice */
float pv_player_level(void);             /* 0..1: how loud your keys are now (the corner speaker) */
uint32_t pv_kicks(void);                 /* kicks so far: a change squashes the creature */
uint32_t pv_snares(void);                /* snares so far: Thump's fur spikes */
