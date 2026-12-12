/* pet_voice: each of your instruments (and its voice) sounds, stays in range, and ends; yours don't open its mouth.
 * Also writes build/instruments.wav (each instrument: a short phrase) to listen to. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "pet_voice.h"
#include "pet_types.h"
static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("  FAIL "); } else printf("  ok   "); printf(__VA_ARGS__); printf("\n"); } while (0)
static FILE *wav;
static unsigned frames;
static void out(const float *l, const float *r, unsigned n)
{
    for (unsigned i = 0; i < n; i++) {
        short s[2] = {(short)(l[i] * 20000), (short)(r[i] * 20000)};
        fwrite(s, 2, 2, wav);
    }
    frames += n;
}
static float play(unsigned src, unsigned note, float *mouth_max, float *lvl_max, float *lr_bal)
{
    float l[128], r[128], peak = 0, el = 0, er = 0;
    pv_player(src);
    *mouth_max = *lvl_max = 0;
    for (int b = 0; b < 300; b++) {                     /* 0.87 s: a note held 0.35 s, then let go */
        if (b == 0) pv_note_on(PV_LANE_PLAYER, note, 100);
        if (b == 120) pv_note_off(PV_LANE_PLAYER, note);
        pv_render(l, r, 128);
        for (int i = 0; i < 128; i++) {
            if (isnan(l[i]) || fabsf(l[i]) > peak) peak = isnan(l[i]) ? 99 : fabsf(l[i]);
            el += l[i] * l[i]; er += r[i] * r[i];
        }
        if (pv_mouth() > *mouth_max) *mouth_max = pv_mouth();
        if (pv_player_level() > *lvl_max) *lvl_max = pv_player_level();
        out(l, r, 128);
    }
    *lr_bal = er > 0 ? el / er : 0;
    return peak;
}
int main(void)
{
    float m, lv, bal;
    unsigned char hdr[44] = {0};
    wav = fopen("build/instruments.wav", "wb");
    fwrite(hdr, 1, 44, wav);
    pv_init(44117.647f);
    pv_species(ENGINE_BELLOWS_VA, 0);
    for (unsigned i = 0; i < PV_INSTRUMENTS; i++) {
        float p = play(i, 60, &m, &lv, &bal);
        CHECK(p > 0.05f && p < 1.2f && m < 0.01f && lv > 0.2f && bal > 1.5f,
              "%-14s peak %.2f, mouth %.2f, speaker %.2f, left/right %.1f", pv_instrument_name(i), p, m, lv, bal);
    }
    {
        float p = play(PV_SRC_ITS_VOICE, 60, &m, &lv, &bal);
        CHECK(p > 0.05f && m > 0.2f && bal < 1.2f, "its voice     peak %.2f, mouth %.2f (it sings what you play), centred %.1f", p, m, bal);
        p = play(PV_SRC_SPECIES(ENGINE_ALGOR_FM, 2), 72, &m, &lv, &bal);
        CHECK(p > 0.05f && m < 0.01f, "another voice peak %.2f, mouth %.2f (an unlocked species: yours, not its)", p, m);
    }
    for (unsigned sp = 0; sp < 4; sp++)                 /* each species talks: a question, then its friend answers */
        for (unsigned who = 0; who < 2; who++) {
            float l[128], r[128], peak = 0, mo = 0, vm = 0;
            int blocks = 0;
            pv_talk(who, sp, 4, who ? PV_SAY_STATEMENT : PV_SAY_QUESTION, who ? -4 : 3);
            while (pv_talking(who) && blocks < 2000) {
                pv_render(l, r, 128);
                for (int i = 0; i < 128; i++) if (isnan(l[i]) || fabsf(l[i]) > peak) peak = isnan(l[i]) ? 99 : fabsf(l[i]);
                if (pv_mouth() > mo) mo = pv_mouth();
                if (pv_vis_mouth() > vm) vm = pv_vis_mouth();
                out(l, r, 128);
                blocks++;
            }
            float secs = blocks * 128 / 44117.647f;
            CHECK(peak > 0.02f && peak < 1.0f && secs > 0.25f && secs < 1.6f && (who ? vm > 0.3f && mo < 0.05f : mo > 0.3f),
                  "talk: species %u, %s: peak %.2f, %.2f s, its mouth %.2f, friend's %.2f", sp, who ? "friend" : "pet ", peak, secs, mo, vm);
            for (int b2 = 0; b2 < 60; b2++) { pv_render(l, r, 128); out(l, r, 128); }
        }
    {                                                   /* the RIFF header */
        unsigned data = frames * 4, sr = 44117, br = sr * 4;
        fseek(wav, 0, SEEK_SET);
        fwrite("RIFF", 1, 4, wav); unsigned v = 36 + data; fwrite(&v, 4, 1, wav);
        fwrite("WAVEfmt ", 1, 8, wav); v = 16; fwrite(&v, 4, 1, wav);
        short f[2] = {1, 2}; fwrite(f, 2, 2, wav); fwrite(&sr, 4, 1, wav); fwrite(&br, 4, 1, wav);
        short g[2] = {4, 16}; fwrite(g, 2, 2, wav); fwrite("data", 1, 4, wav); fwrite(&data, 4, 1, wav);
        fclose(wav);
    }
    printf(fails ? "%d FAILED\n" : "ALL VOICE TESTS PASSED\n", fails);
    return fails != 0;
}
