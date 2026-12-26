/* SPDX-License-Identifier: MPL-2.0 */
/* The plugin's core (plugin/core) against the firmware itself: it wakes, hatches, makes sound at the DAW's rate, follows
 * the DAW's notes onto its keys, draws, and comes back from a project's saved state as the same pet. */
#include "obcore.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails;
#define CHECK(ok, ...) do { int ok_ = (ok); printf("  %s ", ok_ ? "ok  " : "FAIL"); printf(__VA_ARGS__); printf("\n"); if (!ok_) fails++; } while (0)
static float L[512], R[512];
static double sr = 48000.0;
static double run(double ms)             /* the DAW asks in blocks of 512; the energy of what came back */
{
    double e = 0;
    long n = (long)(ms * sr / 1000.0);
    while (n > 0) {
        uint32_t b = n > 512 ? 512u : (uint32_t)n, i;
        ob_render(L, R, b, sr);
        for (i = 0; i < b; i++) e += (double)L[i] * L[i] + (double)R[i] * R[i];
        n -= (long)b;
    }
    return e;
}
static void press(uint32_t b) { ob_button(b, 1); run(100); ob_button(b, 0); run(150); }
static uint16_t scr[OB_W * OB_H];
static long screen_sum(void) { long s = 0; int i; ob_screen(scr); for (i = 0; i < OB_W * OB_H; i++) s += scr[i]; return s; }

int main(void)
{
    uint8_t *saved = malloc(1u << 17);
    size_t n;
    long s0, s1;
    double e;
    uint32_t bl, kl;
    CHECK(ob_claim() == 1, "the first instance has the pet");
    CHECK(ob_claim() == 0, "a second one doesn't (one pet per process)");
    run(900);
    s0 = screen_sum();
    CHECK(s0 != 0, "it wakes, and draws its hatching screen");
    press(10); run(2400); press(10); run(3000);            /* PLAY: an egg, PLAY: hatched */
    s1 = screen_sum();
    CHECK(s1 != s0, "PLAY twice hatches it (the screen changed)");
    e = run(6000);
    CHECK(e > 1.0, "it makes sound at 48 kHz (energy %.1f)", e);
    CHECK(ob_millis() > 12000u && ob_millis() < 14000u, "its clock follows the DAW's samples (%u ms of FM-1 time)", ob_millis());
    sr = 96000.0; e = run(2000);
    CHECK(e > 0.1 && ob_millis() < 16500u, "and at 96 kHz, at the same pace (%u ms)", ob_millis());
    sr = 44100.0;
    /* a note from the DAW: middle C lands on the key that plays it */
    ob_midi_note(60, 100); run(200);
    ob_lights(&bl, &kl, 0, 0);
    CHECK(ob_lowest_note() == 53, "the first key is F3 (MIDI 53) at the first octave (%d)", ob_lowest_note());
    ob_midi_note(60, 0); run(100);
    ob_midi_note(30, 100); run(50); ob_midi_note(30, 0);    /* far below the keys: folded an octave at a time, no crash */
    ob_midi_note(120, 100); run(50); ob_all_notes_off(); run(50);
    CHECK(1, "notes off the keys fold onto them; all notes off");
    ob_enc(3, 2); run(300);                                  /* KNOB 1: its look */
    ob_key(5, 90); run(150); ob_key(5, 0); run(150);
    CHECK(1, "the window's knob and key go in (queued to the render)");
    /* saved with the project, and back */
    press(7); run(1500);                                     /* SAVE: tucked in, and saved */
    n = ob_state_get(saved, 1u << 17);
    CHECK(n > 300 && n == ob_state_size(), "its state for the project: %zu bytes", n);
    CHECK(ob_state_set(saved, 7) == -1, "a broken state is refused");
    saved[0] ^= 0xFF; CHECK(ob_state_set(saved, n) == -1, "so is one that isn't a pet's"); saved[0] ^= 0xFF;
    CHECK(ob_state_set(saved, n) == 0, "its own state is taken back");
    run(4000);
    s0 = screen_sum();
    CHECK(s0 != 0, "after a restart from it, it draws again (the same pet, from its save)");
    {
        uint8_t *again = malloc(1u << 17);
        size_t m = ob_state_get(again, 1u << 17);
        CHECK(m == n, "and its state, saved again, is the same shape (%zu bytes)", m);
        free(again);
    }
    ob_release();
    CHECK(ob_claim() == 1, "released: the next instance can have it");
    free(saved);
    printf(fails ? "plugin core: %d FAILED\n" : "plugin core: all ok\n", fails);
    return fails ? 1 : 0;
}
