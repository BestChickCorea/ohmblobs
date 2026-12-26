/* SPDX-License-Identifier: MPL-2.0 */
/* Ohmblobs in a DAW: the firmware itself (fm1-base's host simulator, as the browser emulator runs it, compiled natively)
 * behind a small API for the plugin (plugin/src). One pet per process: the firmware's state is the simulator's
 * globals, so a second instance gets ob_claim() == 0 and stays silent, saying so.
 *
 * Threads: ob_render, ob_midi_note and ob_restore on the audio thread; ob_key, ob_button, ob_enc from the window
 * (queued, taken at the next render); ob_screen, ob_lights from any thread (copies the render makes). */
#ifndef OBCORE_H
#define OBCORE_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

#define OB_W 240
#define OB_H 240
#define OB_KEYS 27                       /* F3 .. G5 at the first octave (plat.h NKEYS) */
#define OB_BUTTONS 14                    /* plat.h B_*: FX SEL ENV LFO EDIT GLO HOME SAVE ARP SEQ PLAY REC OCT- OCT+ */
#define OB_KNOBS 7                       /* plat.h EN_*: SELECT ALGORITHM PRESETS K1 K2 K3 K4 */

int ob_claim(void);                      /* 1: this instance has the pet; 0: another has it */
void ob_release(void);

/* the pet's saved objects (as the FM-1's flash keeps them): a project's state. Before the first render, the pet wakes
 * up from it; later, the firmware restarts with it */
size_t ob_state_size(void);
size_t ob_state_get(uint8_t *out, size_t max);   /* bytes written */
int ob_state_set(const uint8_t *in, size_t n);   /* 0: taken (applied at the next render); -1: not a pet's state */

void ob_render(float *l, float *r, uint32_t n, double sample_rate);   /* audio, as the FM-1 makes it, at this rate */
void ob_midi_note(uint8_t note, uint8_t velocity);   /* from the DAW (0 velocity: off): onto the key that plays it */
void ob_all_notes_off(void);

void ob_key(uint32_t key, uint32_t velocity);        /* a key of the panel (0 .. OB_KEYS-1), 0 velocity: up */
void ob_button(uint32_t button, int down);
void ob_enc(uint32_t knob, int32_t clicks);

/* the screen as the firmware drew it (RGB565, OB_W x OB_H), copied into out; returns a number that changes with it */
uint32_t ob_screen(uint16_t *out);
void ob_lights(uint32_t *buttons_lit, uint32_t *keys_lit, uint32_t *buttons_dim, uint32_t *keys_dim);
uint32_t ob_backlight(void);             /* 0 .. 16 */
int ob_lowest_note(void);                /* the MIDI note of the first key now (OCT- / OCT+ move it) */
uint32_t ob_millis(void);                /* the FM-1's clock: how long this pet has run in this session */

#ifdef __cplusplus
}
#endif
#endif
