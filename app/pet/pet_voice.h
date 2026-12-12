/* SPDX-License-Identifier: MPL-2.0 */
/* pet_voice: the creature's voice. Four species engines (Algor FM, Bellows VA, Spline wavetable, Thump drums),
 * a drum kit any species can use when Thump visits, and the "Sickness" overlay (drive, sub-octave, wind).
 * Portable C99, float, no allocation; everything runs in the audio interrupt (app_render), so the main loop
 * talks to it only through app.c's key queue. */
#pragma once
#include <stdint.h>

#define PV_VOICES 8                      /* melodic voices, shared by the pet and the player */
#define PV_PRESETS 4                     /* starter "Preset DNA" per species */

enum { PV_LANE_MELODY, PV_LANE_HARMONY, PV_LANE_BASS, PV_LANE_DRUM, PV_LANE_PLAYER };

void pv_init(float sample_rate);
void pv_species(uint32_t engine, uint32_t preset);   /* SynthEngineType, 0..PV_PRESETS-1 */
void pv_visitor(uint32_t engine);                    /* a friend's timbre on HARMONY; ENGINE_COUNT: none */
const char *pv_preset_name(uint32_t engine, uint32_t preset);
void pv_note_on(uint32_t lane, uint32_t note, uint32_t vel);
void pv_note_off(uint32_t lane, uint32_t note);
void pv_drum(uint32_t note, uint32_t vel);           /* GM numbers: 36 kick, 38 snare, 42 hat ... */
void pv_param(uint32_t id, int32_t value);           /* PetSeqParam */
void pv_all_off(void);
void pv_render(float *l, float *r, uint32_t n);      /* writes n frames, about -1..1 */

/* for the screen: read by the main loop, written by the render */
float pv_mouth(void);                    /* 0..1: the loudest voice's envelope (the singing-O) */
uint32_t pv_kicks(void);                 /* kicks so far: a change squashes the creature */
uint32_t pv_snares(void);                /* snares so far: Thump's fur spikes */
