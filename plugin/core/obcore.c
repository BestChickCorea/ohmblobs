/* SPDX-License-Identifier: MPL-2.0 */
/* Ohmblobs in a DAW: see obcore.h. The firmware is fm1-base's web/emu/emu_web.c (the host simulator with the app),
 * compiled natively beside this file with the browser emulator's flags (plugin/firmware_flags.cmake). */
#include "obcore.h"
#include <string.h>
#include <math.h>

/* the emulator's exports (base/web/emu/emu_web.c) */
void web_boot(void);
void web_render(uint32_t n);
float *web_out_l(void);
float *web_out_r(void);
void web_buttons(uint32_t m);
uint32_t web_buttons_get(void);
void web_key(uint32_t k, uint32_t vel, uint32_t press);
void web_enc(int role, int32_t n);
void web_master(uint32_t v);
uint32_t web_lit_buttons(void);
uint32_t web_lit_keys(void);
uint32_t web_dim_buttons(void);
uint32_t web_dim_keys(void);
uint32_t web_backlight(void);
uint16_t *web_fb(void);
uint32_t web_blits(void);
uint32_t web_now(void);
uint8_t *web_store(uint32_t obj);
int web_store_len(uint32_t obj);
void web_store_set_len(uint32_t obj, int n);
uint32_t web_nobj(void);
uint32_t web_store_max(void);
void plat_restart(void);
int app_lowest_note(void);               /* app.c (PLAT_WEB) */

#define FM1_RATE 44117.647f              /* the FM-1's I2S rate: 48 MHz / 1088 */
#define MAGIC 0x4F424C42u                /* "OBLB": a pet's saved state */

/* ---- one pet per process ---- */
static volatile int claimed;
int ob_claim(void) { if (claimed) return 0; claimed = 1; return 1; }
void ob_release(void) { claimed = 0; }

/* ---- input from the window: a small ring, the window writing and the render reading ---- */
enum { Q_KEY, Q_BUTTON, Q_ENC };
typedef struct { uint8_t what, a; int16_t b; } ev_t;
#define QN 256u
static ev_t q[QN];
static volatile uint32_t q_w, q_r;
static void push(uint8_t what, uint8_t a, int16_t b)
{
    uint32_t w = q_w;
    if (w - q_r >= QN) return;           /* (full: a burst of clicks; dropped) */
    q[w % QN].what = what; q[w % QN].a = a; q[w % QN].b = b;
    __atomic_store_n(&q_w, w + 1u, __ATOMIC_RELEASE);
}
void ob_key(uint32_t key, uint32_t velocity) { if (key < OB_KEYS) push(Q_KEY, (uint8_t)key, (int16_t)(velocity > 127u ? 127u : velocity)); }
void ob_button(uint32_t button, int down) { if (button < OB_BUTTONS) push(Q_BUTTON, (uint8_t)button, (int16_t)(down != 0)); }
void ob_enc(uint32_t knob, int32_t clicks) { if (knob < OB_KNOBS) push(Q_ENC, (uint8_t)knob, (int16_t)clicks); }

/* the keys the DAW holds, and the window's, each counted so either letting go doesn't lift the other's. A press lasts
 * at least HOLD ms of FM-1 time: a click's down and up can both come within one audio block, quicker than the
 * firmware's scan, which would never see it (the window's queue waits in order, so SEL + a button keeps its order) */
#define HOLD 50u
static uint8_t key_daw[OB_KEYS], key_ui[OB_KEYS], note_on_key[128];
static uint32_t buttons, key_up_due;     /* (the DAW's keys let go too soon: lifted once HOLD has passed) */
static uint32_t btn_at[OB_BUTTONS], key_at[OB_KEYS];
static void key_update(uint32_t k, uint32_t vel)
{
    const int down = key_daw[k] || key_ui[k];
    if (down) {
        key_up_due &= ~(1u << k);
        if (vel) key_at[k] = web_now();
        web_key(k, vel ? vel : 100u, 0u);
    } else if (web_now() - key_at[k] < HOLD) key_up_due |= 1u << k;
    else web_key(k, 0, 0u);
}
static void take_input(void)
{
    uint32_t r = q_r, w = __atomic_load_n(&q_w, __ATOMIC_ACQUIRE), k;
    const uint32_t now = web_now();
    for (k = 0; k < OB_KEYS; k++)
        if ((key_up_due >> k & 1u) && now - key_at[k] >= HOLD) { key_up_due &= ~(1u << k); web_key(k, 0, 0u); }
    for (; r != w; r++) {
        ev_t e = q[r % QN];
        if (e.what == Q_KEY) {
            if (!e.b && now - key_at[e.a] < HOLD) break;          /* (too soon: this and what follows, later) */
            key_ui[e.a] = e.b ? 1u : 0u;
            key_update(e.a, (uint32_t)e.b);
        } else if (e.what == Q_BUTTON) {
            if (!e.b && now - btn_at[e.a] < HOLD) break;
            if (e.b) btn_at[e.a] = now;
            buttons = e.b ? buttons | 1u << e.a : buttons & ~(1u << e.a);
            web_buttons(buttons);
        } else web_enc(e.a, e.b);
    }
    q_r = r;
}

/* the DAW's notes: onto the key that plays that note now, or, off the keys, the same note an octave in or out */
void ob_midi_note(uint8_t note, uint8_t velocity)
{
    int k;
    if (note > 127u) return;
    if (velocity) {
        k = (int)note - app_lowest_note();
        while (k < 0) k += 12;
        while (k >= OB_KEYS) k -= 12;
        note_on_key[note] = (uint8_t)(k + 1);
        key_daw[k]++;
        key_update((uint32_t)k, velocity);
    } else if (note_on_key[note]) {
        k = note_on_key[note] - 1;
        note_on_key[note] = 0;
        if (key_daw[k]) key_daw[k]--;
        key_update((uint32_t)k, 0);
    }
}
void ob_all_notes_off(void)
{
    uint32_t k;
    memset(note_on_key, 0, sizeof note_on_key);
    for (k = 0; k < OB_KEYS; k++) if (key_daw[k]) { key_daw[k] = 0; key_update(k, 0); }
}

/* ---- the pet's saved objects ---- */
static uint8_t pending[1u << 17];
static size_t pending_n;
static volatile int pending_set;
static int booted;
size_t ob_state_size(void)
{
    size_t n = 8;
    uint32_t o;
    for (o = 0; o < web_nobj(); o++) n += 4u + (web_store_len(o) > 0 ? (size_t)web_store_len(o) : 0u);
    return n;
}
static void put32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }
static uint32_t get32(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
/* MAGIC, the number of objects, then each: its length (0xFFFFFFFF: none) and its bytes */
size_t ob_state_get(uint8_t *out, size_t max)
{
    size_t at = 8;
    uint32_t o, nobj = web_nobj();
    if (__atomic_load_n(&pending_set, __ATOMIC_ACQUIRE)) {   /* (given, not yet woken from: that one) */
        if (pending_n > max) return 0;
        memcpy(out, pending, pending_n);
        return pending_n;
    }
    if (max < 8u) return 0;
    put32(out, MAGIC); put32(out + 4, nobj);
    for (o = 0; o < nobj; o++) {
        int len = web_store_len(o);
        if (at + 4u + (len > 0 ? (size_t)len : 0u) > max) return 0;
        put32(out + at, len < 0 ? 0xFFFFFFFFu : (uint32_t)len); at += 4u;
        if (len > 0) { memcpy(out + at, web_store(o), (size_t)len); at += (size_t)len; }
    }
    return at;
}
static int state_ok(const uint8_t *in, size_t n)
{
    size_t at = 8;
    uint32_t o, nobj;
    if (n < 8u || get32(in) != MAGIC) return 0;
    nobj = get32(in + 4);
    for (o = 0; o < nobj; o++) {
        uint32_t len;
        if (at + 4u > n) return 0;
        len = get32(in + at); at += 4u;
        if (len != 0xFFFFFFFFu) { if (len > web_store_max() || at + len > n) return 0; at += len; }
    }
    return 1;
}
int ob_state_set(const uint8_t *in, size_t n)
{
    if (!state_ok(in, n) || n > sizeof pending) return -1;
    memcpy(pending, in, n);
    pending_n = n;
    __atomic_store_n(&pending_set, 1, __ATOMIC_RELEASE);
    return 0;
}
static void restore(void)
{
    size_t at = 8;
    uint32_t o, nobj = get32(pending + 4);
    for (o = 0; o < nobj && o < web_nobj(); o++) {
        uint32_t len = get32(pending + at); at += 4u;
        if (len == 0xFFFFFFFFu) { web_store_set_len(o, -1); continue; }
        memcpy(web_store(o), pending + at, len);
        web_store_set_len(o, (int)len);
        at += len;
    }
}

/* ---- audio: the firmware's 44.1176 kHz, resampled to the DAW's rate (a cubic between four of its samples) ---- */
static float hist_l[4], hist_r[4];       /* the firmware's last four samples */
static double phase;                     /* where the DAW's next sample falls between hist[1] and hist[2] */
static float blk_l[128], blk_r[128];
static uint32_t blk_at = 128;
static void fm1_sample(float *l, float *r)
{
    if (blk_at >= 128u) {
        take_input();
        web_render(128);
        memcpy(blk_l, web_out_l(), sizeof blk_l);
        memcpy(blk_r, web_out_r(), sizeof blk_r);
        blk_at = 0;
    }
    *l = blk_l[blk_at]; *r = blk_r[blk_at]; blk_at++;
}
static float cubic(const float *y, float t)
{
    float a = -0.5f * y[0] + 1.5f * y[1] - 1.5f * y[2] + 0.5f * y[3];
    float b = y[0] - 2.5f * y[1] + 2.0f * y[2] - 0.5f * y[3];
    float c = -0.5f * y[0] + 0.5f * y[2];
    return ((a * t + b) * t + c) * t + y[1];
}
static uint16_t shown[OB_W * OB_H];
static volatile uint32_t shown_seq;
static uint32_t shown_blits = 0xFFFFFFFFu;
void ob_render(float *l, float *r, uint32_t n, double sample_rate)
{
    const double step = FM1_RATE / (sample_rate > 1000.0 ? sample_rate : 44100.0);
    uint32_t i;
    if (__atomic_load_n(&pending_set, __ATOMIC_ACQUIRE)) {
        restore();
        __atomic_store_n(&pending_set, 0, __ATOMIC_RELEASE);
        if (booted) plat_restart();      /* (a project's pet, after this one woke: it starts again from it) */
    }
    if (!booted) {
        web_master(2800);
        web_boot();
        booted = 1;
    }
    for (i = 0; i < n; i++) {
        while (phase >= 1.0) {
            float sl, sr;
            fm1_sample(&sl, &sr);
            memmove(hist_l, hist_l + 1, 3 * sizeof(float)); hist_l[3] = sl;
            memmove(hist_r, hist_r + 1, 3 * sizeof(float)); hist_r[3] = sr;
            phase -= 1.0;
        }
        l[i] = cubic(hist_l, (float)phase);
        r[i] = cubic(hist_r, (float)phase);
        phase += step;
    }
    if (web_blits() != shown_blits) {    /* the screen changed: a copy for the window */
        shown_blits = web_blits();
        memcpy(shown, web_fb(), sizeof shown);
        __atomic_add_fetch(&shown_seq, 1u, __ATOMIC_RELEASE);
    }
}
uint32_t ob_screen(uint16_t *out)
{
    uint32_t s = __atomic_load_n(&shown_seq, __ATOMIC_ACQUIRE);
    if (out) memcpy(out, shown, sizeof shown);   /* (a frame torn mid-copy heals at the next) */
    return s;
}
void ob_lights(uint32_t *bl, uint32_t *kl, uint32_t *bd, uint32_t *kd)
{
    if (bl) *bl = web_lit_buttons();
    if (kl) *kl = web_lit_keys();
    if (bd) *bd = web_dim_buttons();
    if (kd) *kd = web_dim_keys();
}
uint32_t ob_backlight(void) { return web_backlight(); }
int ob_lowest_note(void) { return booted ? app_lowest_note() : 53; }
uint32_t ob_millis(void) { return web_now(); }
