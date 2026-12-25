/* SPDX-License-Identifier: MPL-2.0 */
/* Ohmblobs's screen: included by app.c (static, in the unity build), drawn on fm1-base's canvas (gfx.c cv_*)
 * in six 240 x 40 strips. Everything is shapes, not bitmaps: spans, discs, ellipses and text, so the rooms and the
 * creature cost no flash for art yet (the paper-doll sprites come later, at the same anchors: pet_gfx.h).
 * Coordinates below are the screen's; each helper clips to the strip being drawn. */

/* ------------------------------------------------------------------ strip helpers --- */
static int32_t sy;                                 /* the strip's top row on the screen */
#define STRIP_H GFX_STRIP_H
#include "pet_art.h"                               /* theme packs: art where a pack has it, these shapes where not */

static const uint32_t ROOM_WALL[8] = {THM_ROOM0_WALL, THM_ROOM1_WALL, THM_ROOM2_WALL, THM_ROOM3_WALL,
                                      THM_ROOM4_WALL, THM_ROOM5_WALL, THM_ROOM6_WALL, THM_ROOM7_WALL};
static const uint32_t ROOM_FLOOR[8] = {THM_ROOM0_FLOOR, THM_ROOM1_FLOOR, THM_ROOM2_FLOOR, THM_ROOM3_FLOOR,
                                       THM_ROOM4_FLOOR, THM_ROOM5_FLOOR, THM_ROOM6_FLOOR, THM_ROOM7_FLOOR};
static const uint32_t ROOM_PROP[8] = {THM_ROOM0_PROP, THM_ROOM1_PROP, THM_ROOM2_PROP, THM_ROOM3_PROP,
                                      THM_ROOM4_PROP, THM_ROOM5_PROP, THM_ROOM6_PROP, THM_ROOM7_PROP};
static const uint32_t S_EGG[4] = {THM_S0_EGG, THM_S1_EGG, THM_S2_EGG, THM_S3_EGG};
static const uint32_t S_BODY[4][3] = {{THM_S0_BODY, THM_S0_BODY_TEEN, THM_S0_BODY_ADULT},
                                      {THM_S1_BODY, THM_S1_BODY_TEEN, THM_S1_BODY_ADULT},
                                      {THM_S2_BODY, THM_S2_BODY_TEEN, THM_S2_BODY_ADULT},
                                      {THM_S3_BODY, THM_S3_BODY_TEEN, THM_S3_BODY_ADULT}};
static const uint32_t METAL_FACE[4] = {0, THM_METAL1_FACE, THM_METAL2_FACE, THM_METAL3_FACE};
static const uint32_t P_PART[8][5] = {{0, 0, 0, 0, 0},   /* head, eyes, chin, hand, back */
    {THM_P1_HEAD, THM_P1_EYES, THM_P1_CHIN, THM_P1_HAND, THM_P1_BACK}, {THM_P2_HEAD, THM_P2_EYES, THM_P2_CHIN, THM_P2_HAND, THM_P2_BACK},
    {THM_P3_HEAD, THM_P3_EYES, THM_P3_CHIN, THM_P3_HAND, THM_P3_BACK}, {THM_P4_HEAD, THM_P4_EYES, THM_P4_CHIN, THM_P4_HAND, THM_P4_BACK},
    {THM_P5_HEAD, THM_P5_EYES, THM_P5_CHIN, THM_P5_HAND, THM_P5_BACK}, {THM_P6_HEAD, THM_P6_EYES, THM_P6_CHIN, THM_P6_HAND, THM_P6_BACK},
    {THM_P7_HEAD, THM_P7_EYES, THM_P7_CHIN, THM_P7_HAND, THM_P7_BACK}};

static inline int32_t isqrt32(int32_t v)
{
    int32_t r = 0, b = 1 << 14;
    if (v <= 0) return 0;
    while (b > v) b >>= 2;
    while (b) {
        if (v >= r + b) { v -= r + b; r = (r >> 1) + b; }
        else r >>= 1;
        b >>= 2;
    }
    return r;
}
static inline int row_in(int32_t y) { return y >= sy && y < sy + STRIP_H; }
static void span(int32_t x0, int32_t x1, int32_t y, uint16_t c)
{
    if (row_in(y) && x1 > x0) cv_rect(x0, y - sy, x1 - x0, 1, c);
}
static void box(int32_t x, int32_t y, int32_t w, int32_t h, uint16_t c)
{
    if (y + h <= sy || y >= sy + STRIP_H || w <= 0 || h <= 0) return;
    cv_rect(x, y - sy, w, h, c);
}
static void ellipse(int32_t cx, int32_t cy, int32_t rx, int32_t ry, uint16_t c)
{
    int32_t y0 = cy - ry, y1 = cy + ry, y;
    if (rx <= 0 || ry <= 0) return;
    if (y0 < sy) y0 = sy;
    if (y1 > sy + STRIP_H - 1) y1 = sy + STRIP_H - 1;
    for (y = y0; y <= y1; y++) {
        int32_t dy = y - cy, hw = isqrt32((rx * rx) * (ry * ry - dy * dy) / (ry * ry));
        span(cx - hw, cx + hw + 1, y, c);
    }
}
static void disc(int32_t cx, int32_t cy, int32_t r, uint16_t c) { ellipse(cx, cy, r, r, c); }
static void tri_up(int32_t cx, int32_t top, int32_t w, int32_t h, uint16_t c)   /* an evergreen, a spike */
{
    int32_t y;
    for (y = 0; y < h; y++) {
        int32_t hw = (y * w) / (2 * h);
        span(cx - hw, cx + hw + 1, top + y, c);
    }
}
static void text(int32_t x, int32_t y, const felucca_font_t *f, const char *s, uint16_t c)
{
    if (y + 32 < sy || y >= sy + STRIP_H) return;
    cv_text(x, y - sy, f, s, c);
}
static void text_c(int32_t cx, int32_t y, const felucca_font_t *f, const char *s, uint16_t c)
{
    text(cx - text_w(f, s) / 2, y, f, s, c);
}
static uint16_t mix(uint16_t a, uint16_t b, uint32_t t)   /* t 0..256 */
{
    uint32_t r = ((a >> 11) * (256u - t) + (b >> 11) * t) >> 8, g = (((a >> 5) & 63u) * (256u - t) + ((b >> 5) & 63u) * t) >> 8,
             bl = ((a & 31u) * (256u - t) + (b & 31u) * t) >> 8;
    return (uint16_t)(r << 11 | g << 5 | bl);
}
static inline uint32_t hash(uint32_t x)
{
    x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; x ^= x >> 16;
    return x;
}

/* ------------------------------------------------------------------ "Misty Timber & Neon" --- */
#define C_NIGHT RGB(18, 22, 38)
#define C_FOG RGB(120, 132, 150)
#define C_PINE RGB(20, 42, 36)
#define C_AMBER RGB(244, 176, 74)
#define C_CEDAR RGB(150, 82, 46)
#define C_NEON_P RGB(255, 70, 170)
#define C_NEON_B RGB(70, 200, 255)
#define C_INK RGB(28, 18, 14)
#define C_CREAM RGB(242, 230, 205)

static void sky_colours(uint16_t *top, uint16_t *bot)   /* the pet clock's sky: night, dawn, day, dusk */
{
    uint32_t h = pet.clock_min / 60u;
    if (h >= 22u || h < 5u) { *top = C_NIGHT; *bot = RGB(70, 60, 96); }
    else if (h < 8u) { *top = RGB(90, 90, 150); *bot = RGB(250, 170, 150); }          /* dawn */
    else if (h < 17u) { *top = RGB(110, 170, 220); *bot = RGB(200, 225, 235); }       /* day */
    else { *top = RGB(80, 60, 120); *bot = RGB(250, 150, 90); }                        /* dusk */
}
static void window_view(int32_t x, int32_t y, int32_t w, int32_t h, uint32_t fx)
{
    int32_t i;
    uint16_t top, bot;
    uint32_t hr = pet.clock_min / 60u;
    sky_colours(&top, &bot);
    box(x - 3, y - 3, w + 6, h + 6, RGB(84, 46, 24));                 /* the frame */
    for (i = 0; i < h; i++) span(x, x + w, y + i, mix(top, bot, (uint32_t)(i * 256 / h)));
    if (hr >= 22u || hr < 5u) disc(x + w - 14, y + 12, 6, RGB(236, 232, 210));       /* the moon */
    else disc(x + 14 + (int32_t)((hr + 19u) % 24u) * (w - 28) / 18, y + 12, 6, RGB(255, 230, 150));   /* the sun, crossing */
    for (i = 0; i < 5; i++) tri_up(x + 6 + i * 15, y + h - 30 - (int32_t)(hash((uint32_t)i) % 10u), 16, 34, C_PINE);
    for (i = 0; i < 6; i++)                                         /* fog drifting */
        span(x, x + w, y + h - 12 + i, mix(C_PINE, C_FOG, (uint32_t)(60 + 20 * i + 30 * (int32_t)fm_sinf((float)(ui.anim + (uint32_t)i * 13u) * 0.03f))));
    if (fx == 1)                                                    /* rain streaks on the glass */
        for (i = 0; i < 9; i++) {
            int32_t rx = x + (int32_t)(hash((uint32_t)i * 31u) % (uint32_t)w), ry = y + (int32_t)((ui.anim * 3u + hash((uint32_t)i) ) % (uint32_t)h);
            box(rx, ry, 1, 6, RGB(150, 170, 200));
        }
    box(x + w / 2 - 1, y, 2, h, RGB(84, 46, 24));                     /* the mullions */
    box(x, y + h / 2 - 1, w, 2, RGB(84, 46, 24));
}

static int lights_dip(void);
static void lamp(int32_t x, int32_t y)       /* the warm amber table lamp, 32 x 32 corner prop (dims when the lights dip) */
{
    int32_t i;
    for (i = 0; i < 14; i++) span(x + 10 - i / 2, x + 22 + i / 2, y + i,
                                  lights_dip() ? RGB(110, 80, 50) : mix(C_AMBER, RGB(255, 220, 150), (uint32_t)(i * 12)));
    box(x + 15, y + 14, 2, 12, RGB(60, 40, 30));
    box(x + 8, y + 26, 16, 6, RGB(70, 44, 30));
}

static void pine_row(int32_t base, uint16_t c, uint32_t seed)
{
    int32_t i;
    for (i = 0; i < 9; i++) {
        int32_t h = 50 + (int32_t)(hash(seed + (uint32_t)i) % 40u);
        tri_up(i * 30 + (int32_t)(hash(seed * 7u + (uint32_t)i) % 12u), base - h, 34, h, c);
    }
}

static void wall(uint32_t room)
{
    int32_t i, y;
    switch (room) {
    case 0:                                                         /* Cozy Cedar Cabin: knotty pine boards */
    default:
        for (i = 0; i < 15; i++) {
            uint16_t c = (i & 1) ? C_CEDAR : RGB(166, 96, 54);
            box(i * 16, 0, 16, GFX_HORIZON_Y, c);
            box(i * 16, 0, 1, GFX_HORIZON_Y, RGB(96, 50, 28));
            disc(i * 16 + 8, (int32_t)(hash((uint32_t)i) % 140u) + 10, 2, RGB(110, 60, 34));   /* a knot */
        }
        window_view(GFX_WINDOW_X, GFX_WINDOW_Y, GFX_WINDOW_W, GFX_WINDOW_H, 2);
        lamp(GFX_CORNER_L_X, GFX_CORNER_Y);
        break;
    case 1:                                                         /* Rainy Late-Night Diner */
        box(0, 0, 240, 100, RGB(214, 200, 170));
        for (y = 0; y < 100; y += 8) box(0, y, 240, 1, RGB(186, 170, 140));
        for (i = 0; i < 240; i += 16) for (y = 0; y < 100; y += 16) box(i + ((y >> 3) & 8), y, 1, 8, RGB(186, 170, 140));
        box(0, 100, 240, 60, RGB(150, 30, 36));                     /* the booth's red */
        box(0, 98, 240, 3, RGB(200, 200, 210));                     /* chrome trim */
        window_view(18, 22, 96, 60, 1);
        box(196, 70, 34, 90, RGB(90, 40, 120));                     /* the jukebox */
        ellipse(213, 76, 17, 12, RGB(90, 40, 120));
        for (i = 0; i < 4; i++) box(200, 84 + i * 14, 26, 3, (ui.anim / 8u + (uint32_t)i) & 1u ? C_NEON_P : C_AMBER);
        break;
    case 2:                                                         /* Foggy Midnight Pines */
        for (y = 0; y < GFX_HORIZON_Y; y++) span(0, 240, y, mix(RGB(8, 10, 24), RGB(40, 48, 70), (uint32_t)(y * 256 / GFX_HORIZON_Y)));
        disc(180, 40, 16, RGB(232, 230, 214));
        pine_row(GFX_HORIZON_Y, RGB(26, 40, 46), 5u);
        pine_row(GFX_HORIZON_Y + 6, C_PINE, 9u);
        for (i = 0; i < 7; i++) {                                   /* embers, rising */
            uint32_t t = (ui.anim * (uint32_t)(i % 3 + 1) + hash((uint32_t)i)) % 90u;
            disc((int32_t)(hash((uint32_t)i * 5u) % 220u) + 10 + (int32_t)(6.0f * fm_sinf((float)t * 0.2f)), 156 - (int32_t)t, 1,
                 t < 60u ? RGB(255, 140, 50) : RGB(150, 60, 30));
        }
        break;
    case 3:                                                         /* Basement Rec-Room: panelling and a neon tube */
        for (i = 0; i < 12; i++) box(i * 20, 0, 20, GFX_HORIZON_Y, (i & 1) ? RGB(112, 70, 40) : RGB(124, 80, 46));
        for (i = 0; i < 12; i++) box(i * 20 + 10, 0, 1, GFX_HORIZON_Y, RGB(80, 48, 28));
        box(20, 28, 200, 4, (ui.anim / 10u & 1u) ? C_NEON_P : RGB(200, 60, 150));
        box(20, 26, 200, 1, RGB(255, 170, 220));
        box(190, 120, 34, 40, RGB(40, 40, 44));                     /* the vinyl crate */
        for (i = 0; i < 6; i++) box(193 + i * 5, 112, 3, 12, i & 1 ? C_NEON_B : C_CREAM);
        break;
    case 4:                                                         /* Misty Street Corner, one stoplight */
        for (y = 0; y < GFX_HORIZON_Y; y++) span(0, 240, y, mix(RGB(40, 44, 80), RGB(170, 120, 120), (uint32_t)(y * 256 / GFX_HORIZON_Y)));
        pine_row(GFX_HORIZON_Y - 10, RGB(60, 64, 84), 13u);
        for (y = 110; y < GFX_HORIZON_Y; y++) span(0, 240, y, mix(RGB(60, 64, 84), C_FOG, (uint32_t)((y - 110) * 4)));
        box(204, 20, 3, 140, RGB(40, 40, 44));
        box(196, 20, 19, 44, RGB(30, 30, 30));
        disc(205, 30, 5, (ui.anim / 50u % 3u) == 0 ? RGB(255, 60, 50) : RGB(70, 20, 20));
        disc(205, 42, 5, (ui.anim / 50u % 3u) == 1 ? RGB(255, 190, 40) : RGB(70, 50, 20));
        disc(205, 54, 5, (ui.anim / 50u % 3u) == 2 ? RGB(60, 255, 130) : RGB(20, 60, 30));
        break;
    case 5:                                                         /* Misty Ridge Overlook */
        for (y = 0; y < GFX_HORIZON_Y; y++) span(0, 240, y, mix(RGB(10, 12, 40), RGB(90, 80, 130), (uint32_t)(y * 256 / GFX_HORIZON_Y)));
        for (i = 0; i < 40; i++) box((int32_t)(hash((uint32_t)i) % 240u), (int32_t)(hash((uint32_t)i * 3u) % 90u), 1, 1,
                                     ((ui.anim + (uint32_t)i * 7u) / 20u & 3u) ? C_CREAM : RGB(90, 90, 120));
        for (i = 0; i < 240; i++) {
            int32_t h = 40 + (int32_t)(18.0f * fm_sinf((float)i * 0.04f) + 10.0f * fm_sinf((float)i * 0.11f + 1.0f));
            span(i, i + 1, GFX_HORIZON_Y - h, RGB(46, 50, 80));
            box(i, GFX_HORIZON_Y - h + 1, 1, h - 1, RGB(46, 50, 80));
        }
        box(150, 70, 3, 80, RGB(200, 220, 240));                    /* the distant waterfall */
        for (i = 0; i < 4; i++) box(0, 140 + i * 5, 240, 2, mix(RGB(46, 50, 80), C_FOG, 120));
        break;
    case 6:                                                         /* Late-Night Corner Bodega */
        box(0, 0, 240, GFX_HORIZON_Y, RGB(206, 214, 200));
        box(0, 0, 240, 6, (ui.anim / 3u & 1u) ? RGB(240, 250, 240) : RGB(220, 232, 220));   /* fluorescent hum */
        for (y = 30; y < 150; y += 30) {
            box(0, y + 22, 240, 4, RGB(120, 120, 130));
            for (i = 0; i < 24; i++) box(i * 10 + 1, y + 6 + (int32_t)(hash((uint32_t)(i + y)) % 6u), 8, 16 - (int32_t)(hash((uint32_t)(i * y)) % 6u),
                                         (uint16_t)(0x8410u | (hash((uint32_t)(i * 13 + y)) & 0x7BEFu)));
        }
        box(196, 60, 36, 30, RGB(30, 30, 40));                      /* the mini arcade screen */
        box(199, 63, 30, 24, (ui.anim / 6u & 1u) ? RGB(60, 255, 120) : RGB(40, 200, 255));
        break;
    case 7:                                                         /* After-Hours Velvet Curtain Stage */
        for (i = 0; i < 240; i++) {
            uint32_t t = (uint32_t)(128 + 110 * fm_sinf((float)i * 0.35f));
            box(i, 0, 1, GFX_HORIZON_Y, mix(RGB(70, 6, 14), RGB(190, 24, 40), t));
        }
        box(20, 70, 3, 90, RGB(60, 50, 40));                        /* the antique floor lamp */
        for (i = 0; i < 12; i++) span(12 - i / 2 + 10, 32 + i / 2, 58 + i, C_AMBER);
        break;
    }
    if (room == 0 || room == 3) {                                   /* the door (it wiggles when a friend rings) */
        int32_t wx = (int32_t)(ui.door * 3.0f * fm_sinf((float)ui.anim * 1.7f));
        box(GFX_DOOR_X + wx, GFX_DOOR_Y, GFX_DOOR_W, GFX_DOOR_H, RGB(96, 54, 30));
        box(GFX_DOOR_X + 6 + wx, GFX_DOOR_Y + 8, GFX_DOOR_W - 12, 36, RGB(110, 64, 36));
        box(GFX_DOOR_X + 6 + wx, GFX_DOOR_Y + 52, GFX_DOOR_W - 12, 36, RGB(110, 64, 36));
        disc(GFX_DOOR_X + GFX_DOOR_W - 8 + wx, GFX_DOOR_Y + 50, 2, C_AMBER);
    }
}

static void floor_(uint32_t room)
{
    int32_t y, i;
    for (y = GFX_HORIZON_Y; y < 240; y++) {
        int32_t d = y - GFX_HORIZON_Y;
        if (!row_in(y)) continue;
        switch (room) {
        case 1: case 6: {                                           /* black & white tile */
            int32_t sz = 16, rowp = (d / 12) & 1;
            for (i = rowp * sz; i < 240; i += 2 * sz) span(i, i + sz, y, room == 1 ? C_INK : RGB(120, 40, 50));
            break;
        }
        case 2: span(0, 240, y, mix(RGB(26, 34, 30), C_FOG, (uint32_t)clamp(160 - d * 3 + (int32_t)(hash((uint32_t)(y + (int32_t)ui.anim / 4)) & 31u), 0, 255))); break;
        case 3: for (i = 0; i < 240; i += 20) span(i, i + 10, y, ((d / 10) & 1) ? C_INK : C_CREAM);
                for (i = 10; i < 240; i += 20) span(i, i + 10, y, ((d / 10) & 1) ? C_CREAM : C_INK);
                break;
        case 4: span(0, 240, y, mix(RGB(50, 52, 60), RGB(80, 84, 96), (uint32_t)(hash((uint32_t)y) & 63u)));
                if (d > 30 && d < 34) for (i = 0; i < 240; i += 40) span(i, i + 20, y, RGB(220, 190, 80));
                break;
        case 5: span(0, 240, y, (d % 10) == 0 ? RGB(70, 50, 36) : RGB(120, 86, 60)); break;
        case 7: {                                                   /* the black & white chevron zigzag */
            int32_t p = d % 16;
            for (i = 0; i < 240; i++) {
                int32_t z = (i + (p < 8 ? p : 16 - p)) / 8;
                if (z & 1) { int32_t s0 = i; while (i < 240 && ((i + (p < 8 ? p : 16 - p)) / 8 & 1)) i++; span(s0, i, y, C_INK); }
            }
            break;
        }
        default: span(0, 240, y, (d % 9) == 0 ? RGB(92, 52, 30) : mix(RGB(150, 92, 52), RGB(170, 108, 62), (uint32_t)(hash((uint32_t)(y / 9)) & 127u))); break;
        }
    }
    if (room == 0) ellipse(120, 196, 76, 14, RGB(140, 60, 50));     /* the braided rug */
    if (room == 0) ellipse(120, 196, 60, 10, RGB(176, 120, 70));
}

static void floor_base(uint32_t room)       /* the light tiles under the dark ones */
{
    uint16_t c = room == 1 ? C_CREAM : room == 6 ? RGB(232, 226, 210) : room == 3 ? C_CREAM : room == 7 ? C_CREAM : 0;
    if (c) box(0, GFX_HORIZON_Y, 240, GFX_FLOOR_H, c);
}

/* ------------------------------------------------------------------ the creature --- */
static const uint16_t LOOKS[6] = {0, RGB(120, 190, 110), RGB(250, 130, 120), RGB(240, 210, 110), RGB(110, 130, 180),
                                  RGB(150, 90, 150)};   /* (KNOB 1, KNOB 4): its own, moss, coral, butter, slate, plum */
static const uint16_t FUR[ENGINE_COUNT][PV_PRESETS] = {
    {RGB(176, 140, 230), RGB(150, 120, 220), RGB(200, 170, 240), RGB(140, 150, 190)},   /* Algor: lilac */
    {RGB(238, 150, 70), RGB(230, 110, 60), RGB(214, 160, 90), RGB(240, 186, 120)},      /* Bellows: amber */
    {RGB(70, 200, 190), RGB(60, 170, 220), RGB(140, 220, 210), RGB(100, 230, 160)},     /* Spline: teal */
    {RGB(230, 80, 110), RGB(210, 60, 160), RGB(240, 110, 90), RGB(190, 90, 60)},        /* Thump: berry */
};

typedef struct {
    int32_t fx, fy;                      /* the foot anchor */
    float sx, sy;                        /* squash & stretch (and size) */
    uint32_t species, preset, metal, persona;
    float mouth;
    int asleep, egg, angry;
    uint32_t stage;
    uint16_t look;                                                  /* its colour (KNOB 1/4), 0: its own */
    uint32_t face;                                                  /* FACE_*: how it feels (app.c face_now) */
    int tear;                                                       /* very sad */
} critter_t;

/* ---- its expressions: a curve of a mouth, brows, cheeks, a tear ---- */
static void curve(int32_t cx, int32_t y, int32_t w, int32_t bend, int32_t thick, uint16_t c)
{                                        /* a mouth's line: bend > 0 a smile (the ends up), < 0 a frown */
    for (int32_t x = -w; x <= w; x++) {
        int32_t dy = bend - bend * x * x / (w * w);                 /* 0 at the ends, bend in the middle */
        box(cx + x, y + dy - thick / 2, 1, thick, c);
    }
}
static void brow(int32_t x, int32_t y, int32_t len, int32_t rise, uint16_t c)
{                                        /* from x (inner end) outward by len (signed); rise: how far the inner end lifts */
    int32_t n = len < 0 ? -len : len;
    for (int32_t i = 0; i <= n; i++) box(x + (len < 0 ? -i : i), y - rise + rise * i / (n ? n : 1), 2, 3, c);
}
static void cheeks(int32_t ecx, int32_t ex, int32_t ey, int32_t er, uint16_t base)
{
    uint16_t pink = mix(base, RGB(255, 110, 150), 150);
    ellipse(ecx - ex - er / 3, ey + er + 6, er * 2 / 3, er / 3 + 1, pink);
    ellipse(ecx + ex + er / 3, ey + er + 6, er * 2 / 3, er / 3 + 1, pink);
}
static void happy_eye(int32_t x, int32_t y, int32_t r)             /* ^ : eyes shut with joy, a soft arch */
{
    curve(x, y + r / 3, r, -(r * 2 / 3), 4, C_INK);
}
static void lid(int32_t x, int32_t y, int32_t r, int32_t down, uint16_t c)   /* a heavy lid over an eye, its edge dark */
{
    for (int32_t dy = -r - 1; dy <= down; dy++) {
        int32_t hw = isqrt32((r + 1) * (r + 1) - dy * dy > 0 ? (r + 1) * (r + 1) - dy * dy : 0);
        span(x - hw, x + hw + 1, y + dy, dy >= down - 1 ? mix(c, C_INK, 170) : c);
    }
}
static void face_mouth(const critter_t *c, int32_t mx, int32_t my, int32_t mw, uint16_t base)
{                                        /* the mouth while it isn't singing */
    const int32_t w = mw > 6 ? mw : 6, t = 3;
    switch (c->face) {
    case FACE_HAPPY: case FACE_LISTEN: curve(mx, my + 2, w, 6, t, C_INK); break;
    case FACE_DELIGHT:                   /* a big open grin, a tongue */
        for (int32_t y = 0; y <= w * 3 / 4; y++) {
            int32_t hw = isqrt32(w * w - (y * 4 / 3) * (y * 4 / 3) > 0 ? w * w - (y * 4 / 3) * (y * 4 / 3) : 0);
            span(mx - hw - 1, mx + hw + 2, my + y, C_INK);
            if (hw > 1) span(mx - hw + 1, mx + hw, my + y, y > w / 3 ? RGB(230, 100, 120) : RGB(90, 20, 30));
        }
        break;
    case FACE_SAD: curve(mx, my + 8, w * 3 / 4, -5, t, C_INK); break;
    case FACE_GRUMPY: box(mx - w * 2 / 3, my + 5, w * 4 / 3, t, C_INK); box(mx + w * 2 / 3 - 2, my + 6, 3, t, C_INK); break;
    case FACE_HUNGRY:                    /* a wobbly mouth, a drip */
        for (int32_t x = -w; x <= w; x++) {
            int32_t k = (x + w) % 8;
            box(mx + x, my + 4 + (k < 4 ? k : 8 - k) - 2, 1, t, C_INK);
        }
        ellipse(mx + w - 2, my + 11 + (int32_t)(rec.calm ? 0u : ui.anim / 6u % 4u), 2, 3, RGB(170, 220, 255));
        break;
    case FACE_YUCK:                      /* bleh: a tongue out */
        curve(mx, my + 7, w * 3 / 4, -3, t, C_INK);
        ellipse(mx + 3, my + 11, 5, 5, RGB(230, 100, 120));
        box(mx + 3, my + 8, 1, 7, RGB(180, 60, 90));
        break;
    case FACE_SLEEPY: case FACE_SURPRISE:
        ellipse(mx, my + 6, c->face == FACE_SURPRISE ? 6 : 4, c->face == FACE_SURPRISE ? 7 : 4, C_INK);
        ellipse(mx, my + 6, c->face == FACE_SURPRISE ? 4 : 2, c->face == FACE_SURPRISE ? 5 : 2, RGB(90, 20, 30));
        break;
    default: curve(mx, my + 3, w * 3 / 4, 3, t, C_INK); break;      /* content: a little smile */
    }
    (void)base;
}

static void fur_body(const critter_t *c, int32_t cx, int32_t cy, int32_t rx, int32_t ry, uint16_t base)
{
    uint16_t shade = mix(base, C_INK, 80), mid = mix(base, C_INK, 38), hi = mix(base, C_CREAM, 70), outline = mix(base, C_INK, 190);
    int32_t y, k, amp = 4 + (int32_t)c->metal * 2 + (ui.spikes_until > plat_ms() && c->species == ENGINE_THUMP_DRUM ? 5 : 0);
    int32_t y0 = cy - ry - 2 > sy ? cy - ry - 2 : sy, y1 = cy + ry + 2 < sy + STRIP_H - 1 ? cy + ry + 2 : sy + STRIP_H - 1;
    for (y = y0; y <= y1; y++) {
        int32_t dy = y - cy, hw, fl, fr;
        if (dy < -ry || dy > ry) continue;
        hw = isqrt32((rx * rx) * (ry * ry - dy * dy) / (ry * ry));
        fl = (int32_t)(hash((uint32_t)(y * 3 + 7) + c->species) % (uint32_t)(amp + 1));   /* shaggy, uneven edges */
        fr = (int32_t)(hash((uint32_t)(y * 5 + 1) + c->species * 9u) % (uint32_t)(amp + 1));
        if (c->metal >= 2 && (y & 3) == 0) { fl += 4; fr += 4; }  /* thrash spikes */
        span(cx - hw - fl - 1, cx + hw + fr + 2, y, outline);
        span(cx - hw - fl, cx + hw + fr + 1, y, base);
        span(cx + hw / 5, cx + hw * 3 / 5, y, mid);               /* the light comes from the lamp, left */
        span(cx + hw * 3 / 5, cx + hw + fr + 1, y, shade);
        if (dy < -ry / 3) span(cx - hw + 4, cx - hw / 4, y, hi);
        for (k = 0; k < 3; k++) {                                 /* strands of shaggy fur */
            uint32_t h = hash((uint32_t)y * 11u + (uint32_t)k * 101u + c->species);
            int32_t sx0 = cx - hw + (int32_t)(h % (uint32_t)(2 * hw + 1));
            if ((h >> 12 & 3u) == 0u) span(sx0, sx0 + 2, y, sx0 > cx ? outline : shade);
        }
    }
}

static void lid(int32_t x, int32_t y, int32_t r, int32_t down, uint16_t c);
static void eye(int32_t x, int32_t y, int32_t r, float lx, float ly, int shut, int half, int paint, uint16_t fur)
{
    disc(x, y, r + 1, C_INK);
    disc(x, y, r, paint ? C_INK : C_CREAM);
    if (shut) { box(x - r, y - 1, 2 * r + 1, 2, C_INK); return; }
    disc(x + (int32_t)(lx * (float)(r - 5)), y + (int32_t)(ly * (float)(r - 5)), r / 2 > 3 ? r / 2 : 3, paint ? C_CREAM : C_INK);
    disc(x + (int32_t)(lx * (float)(r - 5)) - 2, y + (int32_t)(ly * (float)(r - 5)) - 2, 1, paint ? C_INK : RGB(255, 255, 255));
    if (half) lid(x, y, r - 1, half > 1 ? -r / 3 : 0, fur);         /* lids, in its fur: heavy (1), or narrowed (2) */
}

static void props(const critter_t *c, int32_t cx, int32_t top, int32_t ex, int32_t ey, int32_t mouth_y, int32_t mouth_b, int32_t rx)
{
    switch (c->persona) {
    case GENRE_JAZZ_CAT:                                            /* tilted pillbox, horn-rims, soul patch */
        box(cx - 12, top - 14, 26, 12, RGB(40, 40, 52));
        box(cx - 12, top - 6, 26, 3, RGB(200, 160, 60));
        box(cx - ex - 12, ey - 2, 24, 3, C_INK);
        box(cx + ex - 12, ey - 2, 24, 3, C_INK);
        box(cx - 3, mouth_b + 3, 6, 5, C_INK);
        break;
    case GENRE_CLUB_DJ:                                             /* crooked headphones, neon visor */
        ellipse(cx, top + 6, rx + 4, 18, RGB(30, 30, 36));
        ellipse(cx, top + 9, rx - 2, 15, mix(c->look ? c->look : FUR[c->species][c->preset], C_INK, 20));
        box(cx - rx - 8, top + 22, 12, 22, RGB(30, 30, 36));
        box(cx + rx - 4, top + 20, 12, 22, RGB(30, 30, 36));
        box(cx - ex - 12, ey - 6, 2 * ex + 24, 9, RGB(20, 20, 30));
        box(cx - ex - 12, ey - 6, 2 * ex + 24, 2, (ui.anim / 5u & 1u) ? C_NEON_P : C_NEON_B);
        break;
    case GENRE_JUNKYARD_FOLK:                                       /* crumpled porkpie, harmonica rack */
        box(cx - 22, top - 4, 44, 4, RGB(70, 56, 40));
        box(cx - 13, top - 14, 26, 11, RGB(84, 68, 50));
        box(cx - 13, top - 7, 26, 2, RGB(40, 30, 22));
        box(cx - 14, mouth_y - 6, 28, 5, RGB(190, 190, 200));
        box(cx - 16, mouth_y - 6, 2, 20, RGB(150, 150, 160));
        box(cx + 14, mouth_y - 6, 2, 20, RGB(150, 150, 160));
        break;
    case GENRE_AMBIENT_SPACE:                                       /* the Saturn-ringed crown */
        disc(cx, top - 14, 8, RGB(240, 200, 120));
        ellipse(cx, top - 14, 18, 3, RGB(190, 160, 240));
        disc(cx, top - 16, 6, RGB(250, 214, 140));
        break;
    case GENRE_CHIPTUNE:                                            /* the two-tone brick, a pixel heart */
        box(cx + rx - 2, mouth_y + 4, 18, 28, RGB(150, 150, 156));
        box(cx + rx + 1, mouth_y + 7, 12, 10, RGB(140, 170, 60));
        disc(cx + rx + 11, mouth_y + 25, 2, RGB(170, 30, 110));
        disc(cx + rx + 5, mouth_y + 27, 2, RGB(170, 30, 110));
        box(cx - 6, top - 12, 4, 4, RGB(255, 60, 90)); box(cx + 2, top - 12, 4, 4, RGB(255, 60, 90));
        box(cx - 6, top - 8, 12, 4, RGB(255, 60, 90)); box(cx - 2, top - 4, 4, 3, RGB(255, 60, 90));
        break;
    case GENRE_VELVET_CROONER:                                      /* silver pompadour, bow tie, chrome mic */
        ellipse(cx - 4, top - 4, 24, 11, RGB(200, 204, 214));
        ellipse(cx + 4, top - 8, 16, 8, RGB(226, 230, 238));
        box(cx - 12, mouth_b + 6, 10, 8, RGB(30, 30, 40));
        box(cx + 2, mouth_b + 6, 10, 8, RGB(30, 30, 40));
        box(cx - 2, mouth_b + 8, 4, 4, RGB(60, 60, 80));
        box(cx - rx - 10, mouth_y, 3, 34, RGB(120, 120, 130));
        disc(cx - rx - 9, mouth_y - 2, 6, RGB(210, 214, 224));
        break;
    default: break;
    }
}

static void critter(const critter_t *c)
{
    float s = c->sx;
    int32_t rx = (int32_t)(44.0f * c->sx), ry = (int32_t)(46.0f * c->sy);
    int32_t cx = c->fx, cy = c->fy - ry, top = cy - ry;
    uint16_t base = c->look ? c->look : FUR[c->species % ENGINE_COUNT][c->preset % PV_PRESETS];
    int32_t ex = (int32_t)(16.0f * s), ey = top + (int32_t)(4.0f * c->sy), er = (int32_t)(11.0f * s);
    int32_t mh = (int32_t)((float)GFX_MOUTH_H_MIN * s + c->mouth * (float)(GFX_MOUTH_H_MAX - GFX_MOUTH_H_MIN) * s * 0.8f);
    int32_t my = cy - (int32_t)(10.0f * c->sy), mw = (int32_t)(15.0f * s * (0.75f + 0.25f * c->mouth));
    int blink = (plat_ms() - ui.blink_at) < 130u;
    uint32_t q8x = (uint32_t)(c->sx * 256.0f), q8y = (uint32_t)(c->sy * 256.0f);
    uint32_t art_body, bf = ui.anim / 8u;
    int art_props = 0;
    /* where the face and the props go: the placeholder's places, or the body drawing's marker dots */
    int32_t ecx = cx, hx = cx, hy = top, chx = cx, chy = my + mh + 2;   /* hy: the top of the head, where a hat sits */
    int32_t hdx = cx - (int32_t)(52.0f * c->sx), hdy = c->fy - (int32_t)(40.0f * c->sy);
    int32_t bx = cx, by = c->fy - (int32_t)(60.0f * c->sy), mx = cx;
    if (c->egg) {
        uint32_t ids[2] = {S_EGG[c->species % 4u], THM_EGG};
        if (art_chain(ids, 2, ui.anim / 10u, cx, c->fy, 256u, 256u, base, 0)) return;
    }
    if (c->egg) {                                                   /* an egg, speckled in the species' colour */
        int32_t w = (int32_t)(4.0f * fm_sinf((float)ui.anim * 0.15f));
        ellipse(cx + w / 2, c->fy - 46, 36, 48, C_INK);
        ellipse(cx + w / 2, c->fy - 46, 34, 46, C_CREAM);
        for (int i = 0; i < 14; i++)
            disc(cx + w / 2 - 24 + (int32_t)(hash((uint32_t)i * 7u) % 48u), c->fy - 80 + (int32_t)(hash((uint32_t)i * 13u) % 70u), 3, base);
        ellipse(cx + w / 2 - 12, c->fy - 70, 6, 10, RGB(255, 255, 255));
        return;
    }
    /* the shadow, then bat wings behind (the Overlord), then the shaggy body */
    ellipse(cx, c->fy + 2, rx, 6, mix(C_INK, RGB(80, 60, 50), 60));
    {
        uint32_t st = c->stage >= STAGE_ADULT ? 2u : c->stage == STAGE_TEEN ? 1u : 0u;
        uint32_t ids[4] = {st == 2u ? S_BODY[c->species % 4u][2] : 0u, st >= 1u ? S_BODY[c->species % 4u][1] : 0u,
                           S_BODY[c->species % 4u][0], THM_BODY};
        int32_t lx, ly, rx2, ry2;
        art_body = art_pick(ids, 4);
        if (art_point(art_body, bf, ART_P_EYE_L, cx, c->fy, q8x, q8y, 0, &lx, &ly) &&
            art_point(art_body, bf, ART_P_EYE_R, cx, c->fy, q8x, q8y, 0, &rx2, &ry2)) {
            ecx = (lx + rx2) / 2;
            ey = (ly + ry2) / 2;
            if (rx2 - lx > 2) ex = (rx2 - lx) / 2;                  /* two dots: their spacing; one: the usual */
        }
        if (art_point(art_body, bf, ART_P_MOUTH, cx, c->fy, q8x, q8y, 0, &mx, &my)) chy = my + mh + 2;
        if (art_point(art_body, bf, ART_P_HEAD, cx, c->fy, q8x, q8y, 0, &hx, &hy))
            top = hy;                                               /* (the placeholder props sit on the head's top) */
        art_point(art_body, bf, ART_P_CHIN, cx, c->fy, q8x, q8y, 0, &chx, &chy);
        art_point(art_body, bf, ART_P_HAND, cx, c->fy, q8x, q8y, 0, &hdx, &hdy);
        art_point(art_body, bf, ART_P_BACK, cx, c->fy, q8x, q8y, 0, &bx, &by);
    }
    for (int i = 0; i < 5 && c->persona; i++) art_props |= art_has(P_PART[c->persona][i]);   /* any of its props in the pack */
    if (art_props) art_draw(P_PART[c->persona][4], 0, bx, by, q8x, q8y, ART_NONE, 0);
    if ((c->metal >= 3 || c->persona == GENRE_BLACK_METAL) &&
        art_draw(THM_METAL3_CAPE, 0, bx, by, q8x, q8y, ART_NONE, 0)) {
    } else if (c->metal >= 3 || c->persona == GENRE_BLACK_METAL) {  /* the bat-wing cape, scalloped */
        int32_t h = ry + 10, w = rx + 14, r;
        for (r = 0; r < h; r++) {
            int32_t e = r < h / 3 ? w * r / (h / 3) : w - w * (r - h / 3) / (h * 2 / 3) / 2;
            if (r > h / 2 && (r / 6) % 2) e -= 8;                   /* the ribs' scallops */
            span(cx - rx / 2 - e, cx - rx / 2, cy - ry + r, RGB(24, 16, 30));
            span(cx + rx / 2, cx + rx / 2 + e, cy - ry + r, RGB(24, 16, 30));
        }
    }
    if (art_body) art_draw(art_body, bf, cx, c->fy, q8x, q8y, base, 0);
    for (int i = -2; i <= 2 && !art_body; i++) {                    /* the shaggy puppet's tufts, up top */
        int32_t tx = cx + i * rx / 3, th = 12 + (int32_t)(hash((uint32_t)i + 3u) % 6u) + (int32_t)c->metal * 4;
        tri_up(tx, top - th + 6, 12, th, mix(base, C_INK, 190));
        tri_up(tx, top - th + 8, 9, th - 2, base);
    }
    if (!art_body) fur_body(c, cx, cy, rx, ry, base);
    if (c->species == ENGINE_ALGOR_FM) {                            /* six operator orbs, arranged by algorithm */
        for (int i = 0; i < 6; i++) {
            float a = (float)ui.anim * 0.05f + (float)i * 1.047f, wob = (float)(c->preset + 1u) * 0.5f;
            disc(cx + (int32_t)(fm_sinf(a) * (float)(rx + 8)), top - 6 + (int32_t)(fm_sinf(a * wob + 1.57f) * 5.0f), 3,
                 i & 1 ? RGB(250, 240, 255) : RGB(200, 180, 255));
        }
    }
    if (c->metal && art_draw(METAL_FACE[c->metal > 3u ? 3u : c->metal], 0, cx, c->fy, q8x, q8y, ART_NONE, 0)) {
    } else if (c->metal >= 3 || c->persona == GENRE_BLACK_METAL) {  /* corpse paint */
        ellipse(cx, cy - 4, rx - 10, ry / 2, C_CREAM);
        box(cx - 2, cy - 18, 4, 30, C_INK);
    }
    /* the singing-O: its height follows the voice's envelope (a pack's frames: closed .. wide open) */
    if (c->mouth < 0.12f && !c->asleep && c->metal < 3) {
        face_mouth(c, mx, my, mw, base);                            /* quiet: its expression (a pack's mouth sings) */
    } else if (art_has(THM_MOUTH)) {
        uint32_t nf = art_frames(THM_MOUTH), f = (uint32_t)(c->mouth * (float)(nf - 1u) + 0.5f);
        art_draw(THM_MOUTH, f, mx, my, q8x, q8y, ART_NONE, 0);
    } else {
        ellipse(mx, my + mh / 2, mw + 1, mh / 2 + 1, C_INK);
        ellipse(mx, my + mh / 2, mw, mh / 2, RGB(90, 20, 30));
        if (mh > 12) ellipse(mx, my + mh - mh / 4, mw * 2 / 3, mh / 5, RGB(230, 100, 120));
    }
    /* googly eyes, resting on top */
    if (c->face == FACE_DELIGHT && !c->asleep && c->metal < 3) {   /* shut with joy: ^ ^ (over any pack) */
        happy_eye(ecx - ex, ey, er);
        happy_eye(ecx + ex, ey, er);
    } else if (art_has(THM_EYE)) {                                  /* a pack's eyes: the white, the pupil, shut */
        int shut = blink || c->asleep;
        const float lyy = c->face == FACE_SAD || c->face == FACE_HUNGRY ? 0.7f : c->face == FACE_SURPRISE ? 0.0f : ui.look_y;
        const float lxx = c->face == FACE_SURPRISE ? 0.0f : ui.look_x;
        for (int side = -1; side <= 1; side += 2) {
            int32_t x = ecx + side * ex;
            if (shut && art_draw(THM_EYE_SHUT, 0, x, ey, q8x, q8x, ART_NONE, side > 0)) continue;
            art_draw(THM_EYE, 0, x, ey, q8x, q8x, ART_NONE, side > 0);
            if (!shut) art_draw(THM_PUPIL, 0, x + (int32_t)(lxx * 5.0f), ey + (int32_t)(lyy * 5.0f), 256u, 256u, ART_NONE, 0);
            if (!shut && (c->face == FACE_SLEEPY || c->face == FACE_GRUMPY))   /* heavy lids */
                lid(x, ey, er - 2, c->face == FACE_SLEEPY ? 0 : -er / 3, base);
        }
    } else {
        const int big = c->face == FACE_SURPRISE ? 3 : 0;
        const float lyy = c->face == FACE_SAD || c->face == FACE_HUNGRY ? 0.6f : c->face == FACE_SURPRISE ? 0.0f : ui.look_y;
        const float lxx = c->face == FACE_SURPRISE ? 0.0f : ui.look_x;
        const int lids = c->face == FACE_GRUMPY ? 2 : c->persona == GENRE_AMBIENT_SPACE || c->face == FACE_SLEEPY ? 1 : 0;
        eye(ecx - ex, ey, er + big, lxx, lyy, blink || c->asleep, lids, c->metal >= 3, base);
        eye(ecx + ex, ey, er + big, lxx, lyy, blink || c->asleep, lids, c->metal >= 3, base);
    }
    /* brows, cheeks and a tear, over any eyes */
    if (!c->asleep && !c->angry && c->metal < 3) {
        const int32_t by0 = ey - er - 6;
        switch (c->face) {
        case FACE_SAD: case FACE_HUNGRY:                            /* worried: the inner ends up */
            brow(ecx - ex + er / 2, by0, -er - 2, 5, C_INK);
            brow(ecx + ex - er / 2, by0, er + 2, 5, C_INK);
            break;
        case FACE_GRUMPY: case FACE_YUCK:                           /* cross: the inner ends down */
            brow(ecx - ex + er / 2, by0 + 2, -er - 2, -4, C_INK);
            brow(ecx + ex - er / 2, by0 + 2, er + 2, -4, C_INK);
            break;
        case FACE_SURPRISE:                                         /* up and away, arched */
            curve(ecx - ex, by0 - 4, er, -3, 3, C_INK);
            curve(ecx + ex, by0 - 4, er, -3, 3, C_INK);
            break;
        default: break;
        }
        if (c->face == FACE_HAPPY || c->face == FACE_DELIGHT || c->face == FACE_LISTEN) cheeks(ecx, ex, ey, er, base);
        if (c->tear) {                                              /* very sad: a tear, sliding down */
            int32_t slide = rec.calm ? 6 : (int32_t)(ui.anim % 40u) / 2;
            ellipse(ecx - ex - er + 2, ey + er + 2 + slide, 3, 4, RGB(150, 210, 255));
            disc(ecx - ex - er + 1, ey + er + 1 + slide, 1, RGB(235, 248, 255));
        }
    }
    if (c->metal >= 2 && !art_has(METAL_FACE[c->metal > 3u ? 3u : c->metal])) {   /* spiky wristbands */
        box(cx - rx - 4, cy + 10, 8, 10, C_INK);
        box(cx + rx - 4, cy + 10, 8, 10, C_INK);
        tri_up(cx - rx, cy + 4, 6, 6, RGB(200, 200, 210));
        tri_up(cx + rx, cy + 4, 6, 6, RGB(200, 200, 210));
    }
    if (c->metal == 1) box(ecx - ex - 12, ey - er - 6, 24, 3, C_INK);   /* a grungy furrowed brow */
    if (c->angry) {                                                 /* a tantrum: slanted brows, steam from the ears */
        for (int i = 0; i < 12; i++) {
            box(ecx - ex - 10 + i, ey - er - 8 + i / 3, 2, 4, C_INK);
            box(ecx + ex + 9 - i, ey - er - 8 + i / 3, 2, 4, C_INK);
        }
        for (int i = 0; i < 4; i++) {
            int32_t rise = (int32_t)((ui.anim * 2u + (uint32_t)i * 7u) % 28u);
            disc(cx - rx - 4 - rise / 3, cy - 20 - rise, 3, mix(C_CREAM, C_FOG, (uint32_t)(rise * 8)));
            disc(cx + rx + 4 + rise / 3, cy - 20 - rise, 3, mix(C_CREAM, C_FOG, (uint32_t)(rise * 8)));
        }
    }
    if (art_props) {                                                /* a pack's props, at the paper-doll anchors */
        const uint32_t *pp = P_PART[c->persona];
        art_draw(pp[0], 0, hx, hy, 256u, 256u, ART_NONE, 0);
        art_draw(pp[1], 0, ecx, ey, 256u, 256u, ART_NONE, 0);
        art_draw(pp[2], 0, chx, chy, 256u, 256u, ART_NONE, 0);
        art_draw(pp[3], 0, hdx, hdy, 256u, 256u, ART_NONE, 0);
    } else {
        props(c, ecx, top, ex, ey, my, my + mh, rx);
    }
    if (c->asleep) { text(cx + rx, top - 10, &FONT_B, "Z", C_CREAM); text(cx + rx + 12, top - 22, &FONT_XS, "Z", C_CREAM); }
}

/* ------------------------------------------------------------------ HUD, bubble, caption --- */
static void stat_bar(int32_t x, const char *label, uint32_t v, uint16_t c)
{
    text(x, 1, &FONT_XS, label, C_CREAM);
    box(x, 14, 36, 4, RGB(60, 44, 36));
    box(x, 14, (int32_t)(v * 36u / 100u), 4, c);
}

static void hud(void)
{
    char t[16] = "";
    if (!art_draw(THM_UI_HUD, 0, 0, 0, 256u, 256u, ART_NONE, 0)) box(0, 0, 240, GFX_HUD_H, RGB(34, 22, 18));
    if (ui.mode == MODE_HATCH) {
        text_c(120, 2, &FONT_XS, "A NEW DAY IN " BRAND_TOWN, C_AMBER);
        return;
    }
    stat_bar(4, "FOOD", pet.hunger, RGB(240, 170, 80));
    stat_bar(43, "JOY", pet.happiness, RGB(250, 120, 160));
    stat_bar(82, "CLEAN", pet.cleanliness, RGB(110, 210, 240));
    stat_bar(121, "METAL", pet.sickness, RGB(200, 200, 210));
    {                                                               /* the pet clock: sun or moon, and the hour */
        uint32_t h = pet.clock_min / 60u, h12 = h % 12u ? h % 12u : 12u;
        char c[6] = "";
        int nt = h >= 21u || h < 6u;
        disc(168, 6, 4, nt ? RGB(236, 232, 210) : RGB(255, 200, 80));
        if (nt) disc(170, 5, 3, RGB(34, 22, 18));
        int_text((int32_t)h12, c);
        text_cat(c, h < 12u ? "A" : "P");
        text(168 - text_w(&FONT_XS, c) / 2, 10, &FONT_XS, c, C_FOG);
    }
    if (ui.ev == EVT_POSTCARD && ui.mode == MODE_HOME) {    /* a song request: its key, not the song's */
        text_cat(t, NOTE_NAME[ui.day_root % 12u]);
        text_cat(t, " ");
        text_cat(t, MODE_ABBR[ui.req_mode % PET_MODE_COUNT]);
    } else {
        text_cat(t, NOTE_NAME[seq.st_root_pc % 12u]);
        text_cat(t, " ");
        text_cat(t, MODE_ABBR[seq.st_home_mode % PET_MODE_COUNT]);   /* the song's mode, not each bar's */
    }   /* the song's mode, not each bar's (the Overlord's Locrian bars) */
    text(240 - 6 - text_w(&FONT_B, t), 2, &FONT_B, t, rec.musician ? C_NEON_B : C_AMBER);
}

static void chord_badge(void)            /* the chord you hold: its name, and where it sits in today's key */
{
    static const char *const ROMAN[7] = {"I", "II", "III", "IV", "V", "VI", "VII"};
    char t[24] = "", r[12] = "";
    int32_t w, deg;
    if (!ui.chord_ok || rec.musician == 1u || ui.mode != MODE_HOME) return;
    text_cat(t, NOTE_NAME[ui.chord_root % 12u]);
    text_cat(t, pet_chord_suffix(ui.chord_q));
    deg = pet_pc_degree(ui.day_root, (PetMode)ui.day_mode, ui.chord_root);
    if (deg >= 0) {
        const char *rn = ROMAN[deg], *p;
        uint32_t n = 0;
        int lower = pet_chord_is_minorish(ui.chord_q);
        for (p = rn; *p && n < 5u; p++) r[n++] = lower ? (char)(*p - 'A' + 'a') : *p;
        r[n] = 0;
        switch (ui.chord_q) {
        case CHORD_DIM: text_cat(r, "o"); break;
        case CHORD_AUG: text_cat(r, "+"); break;
        case CHORD_MAJ7: text_cat(r, "maj7"); break;
        case CHORD_DOM7: case CHORD_MIN7: text_cat(r, "7"); break;
        case CHORD_HALFDIM7: text_cat(r, "7b5"); break;
        case CHORD_DIM7: text_cat(r, "o7"); break;
        case CHORD_MAJ: case CHORD_MIN: break;
        default: text_cat(r, pet_chord_suffix(ui.chord_q)); break;
        }
    }
    w = text_w(&FONT_B, t) + (r[0] ? text_w(&FONT_XS, r) + 8 : 0) + 12;
    box(240 - 4 - w, 23, w, 17, RGB(40, 28, 60));
    box(240 - 4 - w, 23, w, 1, C_NEON_P);
    text(240 - w + 2, 24, &FONT_B, t, C_CREAM);
    if (r[0]) text(240 - 10 - text_w(&FONT_XS, r), 28, &FONT_XS, r, C_NEON_B);
}

static void star(int32_t cx, int32_t cy, int32_t r, uint16_t c);
static void sparkles(int32_t x, int32_t y)   /* a chord tone landed (bigger: a Smooth Landing, the Target Star) */
{
    uint32_t t = ui.now - ui.sparkle_at;
    int32_t r = ui.sparkle_big ? 6 : 4, i;
    if (!ui.sparkle_at || t > 500u) return;
    for (i = 0; i < (ui.sparkle_big ? 3 : 1); i++) {
        int32_t dx = (int32_t)(hash(ui.sparkle_at + (uint32_t)i) % 50u) - 25, dy = -(int32_t)(t / 25u) - i * 8;
        star(x + dx, y + dy, r - (int32_t)(t / 150u), ui.sparkle_big ? RGB(255, 220, 90) : RGB(220, 240, 255));
    }
}

static void clock_ui(void)               /* the Town Clock: twelve keys, a fifth apart */
{
    uint32_t i;
    int32_t cx = 120, cy = 104, r = 66;
    disc(cx, cy, r + 14, mix(C_INK, RGB(0, 0, 0), 60));
    disc(cx, cy, r + 12, RGB(60, 48, 80));
    for (i = 0; i < 12u; i++) {
        float a = (float)i * 0.5236f - 1.5708f;
        int32_t x = cx + (int32_t)((float)r * fm_cosf(a)), y = cy + (int32_t)((float)r * fm_sinf(a));
        uint8_t pc = (uint8_t)((i * 7u) % 12u);
        int cur = pc == ui.clk_cur, tgt = pc == ui.clk_target && ui.clk_round, seen = rec.clock_seen >> pc & 1u;
        if (tgt) disc(x, y, 12 + (int32_t)((ui.anim / 3u) % 3u), RGB(160, 150, 40));   /* the firefly's glow */
        disc(x, y, cur ? 10 : 8, cur ? C_AMBER : seen ? RGB(110, 90, 140) : RGB(80, 68, 100));
        text_c(x, y - 5, &FONT_XS, NOTE_NAME[pc], cur ? C_INK : C_CREAM);
        if (tgt) {                                                    /* the firefly, hovering by it */
            int32_t fx = x + 9, fy = y - 10 + (int32_t)((ui.anim / 4u) & 1u);
            disc(fx, fy, 3, RGB(255, 245, 140));
            disc(fx - 3, fy - 2, 2, RGB(220, 230, 255));
        }
    }
    {                                                                 /* it, in the middle, looking at where it is */
        float a = (float)clk_station(ui.clk_cur) * 0.5236f - 1.5708f;
        int32_t ex = (int32_t)(3.0f * fm_cosf(a)), ey = (int32_t)(3.0f * fm_sinf(a));
        disc(cx, cy, 18, RGB(150, 110, 200));
        disc(cx - 6, cy - 3, 5, C_CREAM); disc(cx + 6, cy - 3, 5, C_CREAM);
        disc(cx - 6 + ex, cy - 3 + ey, 2, C_INK); disc(cx + 6 + ex, cy - 3 + ey, 2, C_INK);
        box(cx - 3, cy + 7, 6, 2, C_INK);
    }
    {
        char t[12] = "";
        int_text(ui.clk_round, t);
        text_cat(t, " OF 3");
        text(196, 172, &FONT_XS, t, C_CREAM);
    }
}

static void walk_ui(void)                /* the path: five stones, where it is, where it's been */
{
    uint32_t i;
    for (i = 0; i < 5u; i++) {
        int32_t x = 24 + (int32_t)i * 48;
        int cur = i == ui.walk_step, done = i < ui.walk_step;
        if (i < 4u) box(x + 6, 192, 36, 2, done ? C_AMBER : RGB(90, 80, 70));
        disc(x, 193, cur ? 6 : 4, cur ? C_AMBER : done ? RGB(200, 160, 90) : RGB(110, 100, 90));
    }
}

static void sandwich_ui(int32_t x, int32_t y)   /* the mood it wants, over its head; the sandwich below it */
{
    uint32_t m = ui.sw_want % 5u, i;
    if (!ui.sw_round) return;
    switch (m) {
    case 0: disc(x, y, 9, RGB(255, 210, 80));                                   /* sunny */
            for (i = 0; i < 8u; i++) {
                float a = (float)i * 0.785f;
                disc(x + (int32_t)(14.0f * fm_cosf(a)), y + (int32_t)(14.0f * fm_sinf(a)), 2, RGB(255, 210, 80));
            }
            break;
    case 1: ellipse(x, y, 13, 7, RGB(150, 160, 180)); disc(x - 7, y - 4, 6, RGB(150, 160, 180));   /* rainy */
            for (i = 0; i < 4u; i++) box(x - 9 + (int32_t)i * 6, y + 9 + (int32_t)((ui.anim + i * 5u) % 8u), 1, 4, RGB(110, 170, 240));
            break;
    case 2: box(x - 12, y - 2, 10, 5, C_INK); box(x + 2, y - 2, 10, 5, C_INK); box(x - 2, y - 1, 4, 1, C_INK);   /* funky */
            text_c(x + 16 + (int32_t)((ui.anim / 4u) & 2u), y - 14, &FONT_XS, "~", C_NEON_P);
            break;
    case 3: disc(x, y, 8, RGB(240, 236, 200)); disc(x + 4, y - 3, 7, mix(C_INK, RGB(0, 0, 0), 60));   /* dreamy */
            star(x - 12, y - 8, 3, RGB(255, 240, 160)); star(x + 13, y + 6, 2, RGB(255, 240, 160));
            break;
    default: text_c(x, y - 10, &FONT_B, "?", C_CREAM); break;                  /* curious */
    }
    box(170, 150, 56, 5, RGB(220, 180, 120));                                   /* bread, a filling-shaped gap, bread */
    box(173, 155, 50, 4, ui.sw_next_at ? RGB(120, 190, 90) : RGB(60, 40, 30));
    box(170, 159, 56, 5, RGB(220, 180, 120));
    {
        char t[12] = "";
        int_text(ui.sw_round, t);
        text_cat(t, " OF 6");
        text(176, 167, &FONT_XS, t, C_CREAM);
    }
}

static void bubble(void)
{
    char t[16] = "";
    int32_t i;
    if (!art_draw(THM_UI_BUBBLE, 0, GFX_BUBBLE_X, GFX_BUBBLE_Y, 256u, 256u, ART_NONE, 0)) {
        box(GFX_BUBBLE_X + 2, GFX_BUBBLE_Y, GFX_BUBBLE_W - 4, GFX_BUBBLE_H, C_CREAM);
        box(GFX_BUBBLE_X, GFX_BUBBLE_Y + 2, GFX_BUBBLE_W, GFX_BUBBLE_H - 4, C_CREAM);
        disc(GFX_BUBBLE_X + 4, GFX_BUBBLE_Y + GFX_BUBBLE_H + 4, 4, C_CREAM);
        disc(GFX_BUBBLE_X - 4, GFX_BUBBLE_Y + GFX_BUBBLE_H + 12, 2, C_CREAM);
    }
    text_cat(t, FOODS[ui.food].taste);
    text_c(GFX_BUBBLE_X + GFX_BUBBLE_W / 2, GFX_BUBBLE_Y + 2, &FONT_XS, t, C_INK);
    text_c(GFX_BUBBLE_X + GFX_BUBBLE_W / 2, GFX_BUBBLE_Y + 13, &FONT_XS, MODE_NAME[FOODS[ui.food].mode], RGB(150, 40, 60));
    for (i = 0; i < 8; i++)                                         /* the meal: eight notes */
        disc(GFX_BUBBLE_X + 9 + i * 8, GFX_BUBBLE_Y + 30, 2, i < ui.fed_notes ? RGB(200, 90, 60) : RGB(200, 190, 170));
}

static void bulb(int32_t x, int32_t y)
{
    if (art_draw(THM_UI_BULB, ui.anim / 6u, x + 8, y + 8, 256u, 256u, ART_NONE, 0)) return;
    disc(x + 8, y + 6, 7, (ui.anim / 6u & 1u) ? RGB(255, 236, 120) : RGB(255, 214, 80));
    box(x + 5, y + 12, 7, 4, RGB(150, 150, 160));
    text(x + 20, y - 2, &FONT_XS, "!", RGB(255, 236, 120));
}

static void gremlin(int32_t i)
{
    int32_t x = GFX_GREMLIN_ZONE_X + 20 + i * 52 + (int32_t)(4.0f * fm_sinf((float)(ui.anim + (uint32_t)i * 9u) * 0.4f));
    int32_t y = GFX_GREMLIN_ZONE_Y + 18 + (int32_t)(hash((uint32_t)(ui.anim / 2u + (uint32_t)i)) % 3u);
    int32_t k;
    if (art_draw(THM_GREMLIN, ui.anim / 4u + (uint32_t)i, x, y, 256u, 256u, ART_NONE, 0)) {
        if (!rec.musician) text_c(x, y - 22, &FONT_XS, NOTE_NAME[ui.gremlin_note[i]], RGB(200, 255, 120));
        return;
    }
    for (k = 0; k < 10; k++)                                        /* static: a fuzz of noise */
        box(x - 8 + (int32_t)(hash((uint32_t)(k + i * 17) + ui.anim) % 16u), y - 8 + (int32_t)(hash((uint32_t)(k * 3 + i) + ui.anim * 7u) % 16u), 2, 2, RGB(70, 70, 80));
    disc(x, y, 7, RGB(50, 50, 60));
    disc(x - 3, y - 2, 2, RGB(200, 255, 120));
    disc(x + 3, y - 2, 2, RGB(200, 255, 120));
    if (!rec.musician) text_c(x, y - 22, &FONT_XS, NOTE_NAME[ui.gremlin_note[i]], RGB(200, 255, 120));
}

static void caption(void)                 /* big while a knob turns (1.5 s from the last detent) or with Large Text on */
{
    int zoom = ui.zoom_until && (int32_t)(ui.now - ui.zoom_until) < 0;
    if (zoom || rec.big_text) {
        const felucca_font_t *f = text_w(&FONT_M, ui.msg[1]) <= 236 ? &FONT_M : &FONT_B;
        box(0, 184, 240, 56, mix(C_INK, RGB(0, 0, 0), 140));
        text_c(120, 186, &FONT_B, ui.msg[0], C_AMBER);
        text_c(120, f == &FONT_M ? 206 : 212, f, ui.msg[1], C_CREAM);
        return;
    }
    box(0, 202, 240, 38, mix(C_INK, RGB(0, 0, 0), 120));
    text_c(120, 203, &FONT_B, ui.msg[0], C_AMBER);
    text_c(120, 224, &FONT_XS, ui.msg[1], C_CREAM);
}

static void hint_band(void)               /* the activity's standing instruction */
{
    if (rec.big_text) {
        box(0, 198, 240, 42, mix(C_INK, RGB(0, 0, 0), 140));
        text_c(120, 200, &FONT_B, ui.hint[0], C_AMBER);
        text_c(120, 220, text_w(&FONT_B, ui.hint[1]) <= 236 ? &FONT_B : &FONT_XS, ui.hint[1], C_CREAM);
        return;
    }
    box(0, 212, 240, 28, mix(C_INK, RGB(0, 0, 0), 120));
    text_c(120, 213, &FONT_XS, ui.hint[0], C_AMBER);
    text_c(120, 226, &FONT_XS, ui.hint[1], C_CREAM);
}

/* ------------------------------------------------------------------ the activities --- */
static void diner_overlay(void)           /* the Corner Diner Booth slides up: counter, steaming mugs, modal pie */
{
    int32_t y = GFX_DINER_Y + (int32_t)((1.0f - ui.diner) * (float)GFX_DINER_H), i;
    int32_t dy = y - GFX_DINER_Y;
    if (art_draw(THM_DINER_COUNTER, 0, 0, y, 256u, 256u, ART_NONE, 0)) {
        art_draw(THM_DINER_MUG, ui.anim / 8u, GFX_MUG_RES_X + 9, GFX_MUG_Y + 24 + dy, 256u, 256u, ART_NONE, 0);
        art_draw(THM_DINER_MUG, ui.anim / 8u + 1u, GFX_MUG_VIS_X + 9, GFX_MUG_Y + 24 + dy, 256u, 256u, ART_NONE, 1);
        art_draw(THM_DINER_PIE, 0, GFX_PIE_X, GFX_PIE_Y + dy + 12, 256u, 256u, ART_NONE, 0);
        for (i = 0; i < 12; i++) disc(24 + i * 17, 232, 2, i < (int32_t)ui.fed_notes ? C_AMBER : RGB(100, 40, 40));
        return;
    }
    box(0, y, 240, GFX_DINER_H, RGB(150, 30, 36));
    box(0, y, 240, GFX_DINER_TOP_H, RGB(214, 220, 228));
    box(0, y + GFX_DINER_TOP_H, 240, 2, RGB(120, 126, 140));
    for (i = 0; i < 240; i += 24) box(i, y + 16, 12, 4, RGB(180, 50, 56));
    for (i = 0; i < 2; i++) {
        int32_t mx = i ? GFX_MUG_VIS_X : GFX_MUG_RES_X, my = GFX_MUG_Y + dy, k;
        if (art_draw(THM_DINER_MUG, ui.anim / 8u + (uint32_t)i, mx + 9, my + 24, 256u, 256u, ART_NONE, i)) continue;
        box(mx, my + 4, 18, 20, C_CREAM);
        box(mx + 18, my + 9, 5, 9, C_CREAM);
        box(mx + 2, my + 6, 14, 4, RGB(90, 50, 30));
        for (k = 0; k < 3; k++)                                         /* steam */
            disc(mx + 9 + (int32_t)(4.0f * fm_sinf((float)(ui.anim + (uint32_t)k * 9u) * 0.2f)), my - 6 - k * 9 - (int32_t)(ui.anim % 9u), 3 - k / 2,
                 mix(C_CREAM, RGB(150, 30, 36), (uint32_t)(80 + k * 50)));
    }
    tri_up(GFX_PIE_X, GFX_PIE_Y + dy + 4, 26, 18, RGB(226, 170, 90));     /* a slice of modal pie */
    box(GFX_PIE_X - 13, GFX_PIE_Y + dy + 22, 26, 3, RGB(170, 90, 50));
    for (i = 0; i < 12; i++)
        disc(24 + i * 17, 232 + 0 * dy, 2, i < (int32_t)ui.fed_notes ? C_AMBER : RGB(100, 40, 40));
}

static void star(int32_t cx, int32_t cy, int32_t r, uint16_t c)   /* a five-pointed star: each pixel tested */
{
    float px[10], py[10];
    int32_t x, y, i, j;
    for (i = 0; i < 10; i++) {           /* the outer points and the inner corners, from the top */
        float a = -1.5707963f + (float)i * 0.6283185f, rr = (i & 1) ? (float)r * 0.42f : (float)r;
        px[i] = rr * fm_cosf(a);
        py[i] = rr * fm_sinf(a);
    }
    for (y = -r; y <= r; y++)
        for (x = -r; x <= r; x++) {
            int in = 0;
            for (i = 0, j = 9; i < 10; j = i++)   /* even-odd: inside the outline */
                if (((py[i] > (float)y) != (py[j] > (float)y)) &&
                    ((float)x < (px[j] - px[i]) * ((float)y - py[i]) / (py[j] - py[i]) + px[i]))
                    in = !in;
            if (in) span(cx + x, cx + x + 1, cy + y, c);
        }
}

static void bounce_ui(void)
{
    int32_t i;
    for (i = 0; i < (int32_t)BOUNCE_ROUNDS; i++) {                /* each round: missed, right, a silver or gold star */
        uint32_t r = ui.bstar[i];
        if (r >= 3u) star(14 + i * 14, 31, 6, r == 4u ? RGB(255, 210, 60) : RGB(200, 210, 225));
        else disc(14 + i * 14, 30, 4, r == 2u ? RGB(110, 230, 140) : r == 1u ? RGB(220, 70, 60) : RGB(80, 60, 50));
    }
    if (ui.phase == 4u) text_c(204, 60, &FONT_M, "?", C_AMBER);
    if (ui.phase == 5u) box(172, 58, 64, 20, mix(C_INK, RGB(0, 0, 0), 120));   /* (readable on any wall) */
    if (ui.phase == 5u)
        text_c(204, 60, &FONT_B, ui.result == 3 ? "GOLD!" : ui.result == 2 ? "SILVER!" : ui.result > 0 ? "YES!" : "NOPE",
               ui.result == 3 ? RGB(255, 210, 60) : ui.result == 2 ? RGB(200, 210, 225) : ui.result > 0 ? RGB(110, 230, 140) : RGB(240, 90, 70));
}

static void hurdles_ui(void)
{
    int32_t i, off = (int32_t)(ui.now - ui.beat0), p = (int32_t)ui.period;
    for (i = 0; i < (int32_t)HURDLES; i++) {                             /* each hurdle arrives at the pet on its beat */
        int32_t x = GFX_FOOT_X + (i * p - off) * 60 / p;
        if (x < -10 || x > 250) continue;
        if (art_draw(THM_HURDLE, 0, x, 193, 256u, 256u, ART_NONE, 0)) continue;
        box(x - 10, 172, 3, 22, C_CREAM);
        box(x + 8, 172, 3, 22, C_CREAM);
        box(x - 10, 172, 21, 4, i < (int32_t)ui.hits + (int32_t)ui.misses && off > i * p ? RGB(110, 230, 140) : RGB(230, 70, 60));
    }
    if (off < 0) {                                                       /* the count-in */
        char t[2] = {(char)('1' + (4 + off / p) % 4), 0};
        text_c(206, 56, &FONT_M, t, C_AMBER);
    } else {
        char t[12] = "";
        int_text(ui.hits, t);
        text(196, 52, &FONT_B, t, RGB(110, 230, 140));
    }
}

static void tantrum_ui(void)
{
    char t[16] = "";
    int32_t i;
    for (i = 0; i < 6; i++)                                              /* the taps so far */
        disc(14 + i * 12, 30, 4, i < (int32_t)ui.ntaps ? C_AMBER : RGB(80, 60, 50));
    int_text(ui.bpm, t);
    text_cat(t, " BPM");
    text(90, 24, &FONT_XS, t, RGB(240, 90, 70));
}

static void hatch_panel(void)
{
    char t[40] = "DNA: ";
    char k[24] = "";
    box(0, 174, 240, 66, mix(C_INK, RGB(0, 0, 0), 120));
    text_cat(k, SPECIES[ui.egg]);
    text_cat(k, "  ");
    text_cat(k, SPECIES_KIND[ui.egg]);
    text_c(120, 175, &FONT_B, k, C_AMBER);
    text_c(120, 193, &FONT_XS, SPECIES_LINE[ui.egg], C_CREAM);
    text_cat(t, pv_preset_name(ui.egg, ui.egg_preset));
    text_c(120, 207, &FONT_XS, t, RGB(200, 200, 210));
    text_c(120, 224, &FONT_XS, "SELECT EGG   PRESETS DNA   PLAY HATCH", RGB(160, 150, 140));
}

/* ------------------------------------------------------------------ the body's motion --- */
static void body_step(uint32_t now)
{
    uint32_t k = pv_kicks(), s = pv_snares();
    ui.anim++;
    if (k != ui.last_kicks) { ui.last_kicks = k; ui.squash = 1.0f; }         /* Thump squashes flat on kicks */
    if (s != ui.last_snares) { ui.last_snares = s; ui.spikes_until = now + 120u; }
    ui.squash *= 0.82f;
    ui.stretch *= 0.9f;
    if (pet.engine != ENGINE_BELLOWS_VA) ui.inflate *= 0.94f;               /* Bellows keeps its breath */
    ui.look_x *= 0.97f;
    ui.look_y *= 0.97f;
    ui.door *= 0.95f;
    ui.diner += ((ui.mode == MODE_DINER ? 1.0f : 0.0f) - ui.diner) * 0.15f;
    ui.bob *= 0.8f;
    for (k = 0; k < 8u; k++)                                                /* your notes drift up, then fade */
        if (ui.fly[k].age && ++ui.fly[k].age > 60u) ui.fly[k].age = 0;
    if (now - ui.blink_at > 2500u + (hash(ui.blink_at) % 3000u)) ui.blink_at = now;
}

/* ------------------------------------------------------------------ you, playing --- */
#define SPK_X 20                                   /* your speaker's foot, front left on the floor */
#define SPK_Y 198
static void note_glyph(int32_t x, int32_t y, uint32_t kind, uint16_t c)   /* a quaver, a crotchet, two beamed... */
{
    if (art_draw(THM_UI_NOTE, kind, x, y, 256u, 256u, ART_NONE, 0)) return;
    ellipse(x - 2, y + 4, 3, 2, c);
    box(x, y - 5, 1, 9, c);
    if (kind & 1u) box(x + 1, y - 5, 3, 2, c);
    if (kind & 2u) { box(x + 5, y - 3, 1, 9, c); ellipse(x + 3, y + 6, 3, 2, c); box(x, y - 5, 6, 2, c); }
}
static void speaker(void)                          /* your instrument's place in the cabin, sound lines as you play */
{
    float lv = pv_player_level();
    uint32_t n = lv > 0.55f ? 3u : lv > 0.25f ? 2u : lv > 0.04f ? 1u : 0u, i;
    if (!art_draw(THM_UI_SPEAKER, n, SPK_X, SPK_Y, 256u, 256u, ART_NONE, 0)) {
        box(SPK_X - 11, SPK_Y - 30, 22, 30, RGB(92, 58, 38));          /* a little wooden cabinet */
        box(SPK_X - 10, SPK_Y - 29, 20, 28, RGB(122, 80, 52));
        disc(SPK_X, SPK_Y - 19, 7 + (n ? 1 : 0), RGB(40, 30, 26));     /* the cone pumps */
        disc(SPK_X, SPK_Y - 19, 3, RGB(90, 70, 60));
        disc(SPK_X, SPK_Y - 6, 2, RGB(40, 30, 26));
        box(SPK_X - 8, SPK_Y - 2, 3, 2, C_INK);
        box(SPK_X + 5, SPK_Y - 2, 3, 2, C_INK);
    }
    for (i = 0; i < n; i++) {                      /* sound lines, toward the pet */
        int32_t r = 13 + (int32_t)i * 6 + (int32_t)(ui.anim % 6u), a;
        for (a = -r * 6 / 10; a <= r * 6 / 10; a++) {
            int32_t x = SPK_X + isqrt32((uint32_t)(r * r - a * a));
            span(x, x + 1, SPK_Y - 19 + a, mix(C_CREAM, C_AMBER, (uint32_t)(i * 70)));
        }
    }
}
static void flying_notes(int32_t mouth_x, int32_t mouth_y)   /* the notes you play, drifting up and fading */
{
    uint32_t i;
    for (i = 0; i < 8u; i++) {
        uint32_t a = ui.fly[i].age;
        int32_t x, y;
        if (!a) continue;
        if (ui.fly[i].x)                           /* from your speaker */
            x = SPK_X + 6 + (int32_t)a / 2 + (int32_t)(4.0f * fm_sinf((float)a * 0.2f + (float)i)), y = SPK_Y - 34 - (int32_t)a;
        else                                       /* from its mouth: you're playing its voice */
            x = mouth_x + 14 + (int32_t)a / 3, y = mouth_y - (int32_t)a;
        note_glyph(x, y, ui.fly[i].kind, a < 30u ? C_AMBER : mix(C_AMBER, C_FOG, (a - 30u) * 8u > 255u ? 255u : (a - 30u) * 8u));
    }
}

/* ------------------------------------------------------------------ things that happen --- */
static void view_rect(int32_t *x, int32_t *y, int32_t *w, int32_t *h)   /* where the outside shows, in this room */
{
    switch (pet.room) {
    case 0: *x = GFX_WINDOW_X; *y = GFX_WINDOW_Y; *w = GFX_WINDOW_W; *h = GFX_WINDOW_H; break;
    case 1: *x = 18; *y = 22; *w = 96; *h = 60; break;
    default: *x = 0; *y = 24; *w = 240; *h = GFX_HORIZON_Y - 24; break;   /* outdoors: the sky */
    }
}
static void weather_draw(void)            /* outside, by KNOB 3: fog, rain or snow in the window (or the sky) */
{
    int32_t x, y, w, h, i;
    if (!pet.weather || ui.ev == EVT_RAIN) return;
    view_rect(&x, &y, &w, &h);
    if (pet.weather == 1u) {                                        /* fog: soft wisps drifting low (dotted, not lines) */
        int32_t n = w > 100 ? 6 : 3;
        for (i = 0; i < n; i++) {
            int32_t len = (w > 100 ? 50 : 22) + (int32_t)(hash((uint32_t)i * 7u) % 30u), r;
            int32_t wx = x + (int32_t)((hash((uint32_t)i * 13u) + ui.anim / 3u) % (uint32_t)(w + len)) - len / 2;
            int32_t wy = y + h - (w > 100 ? 14 : 10) - (int32_t)(hash((uint32_t)i * 29u) % (uint32_t)(h / 3));
            for (r = 0; r < 3; r++) {                               /* three rows, thinner at the ends, every other dot */
                int32_t inset = r == 1 ? 0 : len / 5, xx;
                for (xx = wx + inset + (r & 1); xx < wx + len - inset; xx += 2)
                    if (xx > x && xx < x + w) box(xx, wy + r, 1, 1, r == 1 ? C_CREAM : C_FOG);
            }
        }
    } else if (pet.weather == 2u) {                                 /* rain */
        for (i = 0; i < (w > 100 ? 30 : 10); i++)
            box(x + (int32_t)(hash((uint32_t)i * 31u) % (uint32_t)w), y + (int32_t)((ui.anim * 4u + hash((uint32_t)i)) % (uint32_t)(h - 6)), 1, 6,
                RGB(160, 180, 210));
    } else {                                                        /* snow: flakes drifting down, swaying */
        for (i = 0; i < (w > 100 ? 40 : 14); i++) {
            int32_t fx = x + (int32_t)(hash((uint32_t)i * 17u) % (uint32_t)w) + (int32_t)(3.0f * fm_sinf((float)(ui.anim + (uint32_t)i * 9u) * 0.05f));
            int32_t fy = y + (int32_t)((ui.anim + hash((uint32_t)i)) % (uint32_t)(h - 2));
            if (fx > x && fx < x + w - 2) box(fx, fy, 2, 2, C_CREAM);
        }
    }
}
static int lights_dip(void)               /* the flicker's three short dips, then steady */
{
    uint32_t t = ui.now - ui.ev_t0;
    return !rec.calm && ui.ev == EVT_FLICKER && ((t > 200u && t < 320u) || (t > 700u && t < 760u) || (t > 1300u && t < 1500u));
}
static void bulb_flicker(void)            /* the lights flicker: a bare bulb on its cord, stuttering, a spark or two */
{
    uint32_t t = ui.now - ui.ev_t0;
    int on = !lights_dip();
    int32_t bx = 104, by = 34 + (int32_t)(2.0f * fm_sinf((float)t * 0.01f));
    box(bx, 0, 1, by - 6, C_INK);                                   /* the cord, swaying a little */
    box(bx - 3, by - 7, 7, 4, RGB(110, 100, 90));
    disc(bx, by, 6, on ? RGB(255, 236, 150) : RGB(90, 84, 70));
    if (on) disc(bx - 2, by - 2, 2, RGB(255, 255, 230));
    if (!on && !rec.calm && (t / 40u) & 1u) {                       /* a spark */
        box(bx + 7, by - 3, 3, 1, C_AMBER);
        box(bx + 9, by - 5, 1, 3, C_AMBER);
    }
}
static void event_draw(void)
{
    int32_t x, y, w, h, i;
    uint32_t t = ui.now - ui.ev_t0;
    view_rect(&x, &y, &w, &h);
    switch (ui.ev) {
    case EVT_RAIN:
        for (i = 0; i < (w > 100 ? 40 : 12); i++) {
            int32_t rx = x + (int32_t)(hash((uint32_t)i * 31u) % (uint32_t)w),
                    ry = y + (int32_t)((ui.anim * 4u + hash((uint32_t)i)) % (uint32_t)(h - 6));
            box(rx, ry, 1, 6, RGB(160, 180, 210));
        }
        if (w > 100) for (i = 0; i < 6; i++)                        /* outdoors: splashes on the ground */
            box((int32_t)(hash((uint32_t)i * 7u + ui.anim / 3u) % 240u), GFX_HORIZON_Y + 4 + (int32_t)(hash((uint32_t)i) % 30u), 3, 1, RGB(170, 190, 220));
        break;
    case EVT_BIRD: case EVT_OWL: {                                  /* on the sill (or a branch), singing */
        int owl = ui.ev == EVT_OWL;
        int32_t bx = x + (w > 100 ? 40 : 14), by = y + h - 8, open = (ui.call_phase & 1u) && ui.call_phase < ui.call_n * 2u;
        if (owl) {
            ellipse(bx, by - 9, 7, 10, RGB(120, 96, 70));
            tri_up(bx - 5, by - 22, 3, 5, RGB(120, 96, 70));
            tri_up(bx + 5, by - 22, 3, 5, RGB(120, 96, 70));
            disc(bx - 3, by - 13, 3, RGB(250, 220, 120)); disc(bx + 3, by - 13, 3, RGB(250, 220, 120));
            disc(bx - 3, by - 13, 1, C_INK); disc(bx + 3, by - 13, 1, C_INK);
            box(bx - 1, by - 10 + (open ? 1 : 0), 2, 2 + (open ? 1 : 0), RGB(230, 170, 60));
        } else {
            int32_t hop = (int32_t)((ui.anim / 6u) & 1u);
            static const uint16_t BODY[6] = {RGB(150, 150, 150), RGB(190, 170, 150), RGB(70, 110, 170), 0,
                                             RGB(200, 40, 40), RGB(40, 40, 50)};
            static const uint16_t HEAD[6] = {RGB(30, 30, 30), RGB(170, 150, 130), RGB(50, 70, 120), 0,
                                             RGB(170, 30, 30), RGB(20, 20, 30)};
            uint32_t kind = ui.bird_called ? (ui.bird_called - 1u) % 6u : 2u;   /* a called bird, or the jay */
            ellipse(bx, by - 5 - hop, 6, 5, BODY[kind]);                /* a Steller's jay, roughly (or who you called) */
            disc(bx + 5, by - 10 - hop, 4, HEAD[kind]);
            tri_up(bx + 5, by - 18 - hop, 2, 5, RGB(30, 40, 80));
            disc(bx + 6, by - 11 - hop, 1, C_CREAM);
            box(bx + 9, by - 10 - hop + (open ? -1 : 0), 3, open ? 3 : 1, RGB(40, 40, 40));
            box(bx - 9, by - 5 - hop, 4, 2, RGB(40, 60, 110));
        }
        if (open) note_glyph(bx - 14, by - 22 - (int32_t)(t / 60u % 6u), ui.call_phase / 2u, owl ? RGB(250, 220, 120) : C_CREAM);
        for (i = 0; i < ui.call_i; i++) disc(bx - 6 + i * 6, by + 6, 2, C_NEON_B);   /* the notes you've echoed */
        break;
    }
    case EVT_DEER: {                                                /* across the view, slowly */
        int32_t dx = x + w + 10 - (int32_t)(t * (uint32_t)(w + 40) / 9000u), dy = y + h - (w > 100 ? 18 : 6);
        uint16_t c = RGB(140, 96, 60);
        if (dx < x - 30) break;
        ellipse(dx, dy - 10, 10, 5, c);
        box(dx - 8, dy - 6, 2, 8 + (int32_t)((ui.anim / 4u) & 1u), c);
        box(dx + 6, dy - 6, 2, 8 + (int32_t)(((ui.anim / 4u) + 1u) & 1u), c);
        box(dx - 12, dy - 20, 3, 10, c);
        ellipse(dx - 13, dy - 21, 4, 3, c);
        box(dx - 14, dy - 28, 1, 5, RGB(90, 60, 40)); box(dx - 11, dy - 28, 1, 5, RGB(90, 60, 40));
        box(dx + 9, dy - 13, 2, 2, C_CREAM);
        break;
    }
    case EVT_POSTCARD: {                                            /* on the floor by the door, a stamp and wavy lines */
        int32_t px = 66, py = 188;
        char k[12] = "";
        box(px - 22, py - 11, 44, 22, C_CREAM);
        box(px - 22, py - 11, 44, 1, RGB(180, 160, 130));
        box(px + 12, py - 8, 7, 8, RGB(200, 60, 60));                  /* the stamp */
        text_cat(k, NOTE_NAME[ui.day_root % 12u]);                       /* what it asks for, written on it */
        text_cat(k, " ");
        text_cat(k, MODE_ABBR[ui.req_mode % PET_MODE_COUNT]);
        text(px - 19, py - 7, &FONT_XS, k, RGB(60, 40, 90));
        text_set(k, "");
        int_text((int32_t)ui.req_n, k);
        text_cat(k, "/8");
        text(px - 19, py + 2, &FONT_XS, k, RGB(120, 100, 90));
        break;
    }
    case EVT_HICCUPS:
        if (t % 1700u < 500u && t > 800u) text(GFX_FOOT_X + 30, 100, &FONT_B, "HIC!", C_CREAM);
        break;
    case EVT_FLICKER: bulb_flicker(); break;
    default: break;
    }
}

static void talk_bubble(int32_t x, int32_t y, uint32_t contour)   /* what it's saying, roughly: ? ! ... or a grumble */
{
    static const char *const G[4] = {"...", "?", "!", "#@!"};
    int32_t w = text_w(&FONT_XS, G[contour & 3u]) + 10;
    box(x - w / 2, y - 16, w, 15, C_CREAM);
    box(x - w / 2 + 1, y - 17, w - 2, 17, C_CREAM);
    tri_up(x - 3, y - 1, 3, 4, C_CREAM);
    text_c(x, y - 17, &FONT_XS, G[contour & 3u], C_INK);
}

/* ------------------------------------------------------------------ the trophy room --- */
static void badge(int32_t x, int32_t y, uint32_t a, int earned, int sel)
{
    int shine = earned && ui.award_at && a == ui.award_new && ui.now - ui.award_at < 4000u && (ui.anim / 4u & 1u);
    if (sel) disc(x, y, 15, C_CREAM);
    if (earned && art_draw(THM_UI_AWARD, a, x, y, 256u, 256u, ART_NONE, 0)) return;
    if (earned) {
        tri_up(x - 6, y + 4, 5, 9, RGB(60, 110, 170));             /* the ribbon */
        tri_up(x + 6, y + 4, 5, 9, RGB(170, 50, 60));
        disc(x, y, 12, RGB(150, 96, 30));
        disc(x, y, 10, shine ? RGB(255, 236, 150) : C_AMBER);
        disc(x - 3, y - 3, 3, RGB(255, 230, 170));
        text_c(x, y - 5, &FONT_XS, AWARDS[a].name[0] == '1' ? (a == A_NOTES1K ? "1K" : "10K") : (char[]){AWARDS[a].name[0], 0},
               RGB(110, 60, 20));
    } else {
        disc(x, y, 11, RGB(70, 52, 42));
        disc(x, y, 9, RGB(44, 32, 28));
        text_c(x, y - 5, &FONT_XS, "?", RGB(110, 90, 80));
    }
}
static void row(int32_t y, const char *label, const char *val, uint16_t c)
{
    text(12, y, &FONT_XS, label, C_CREAM);
    text(228 - text_w(&FONT_XS, val), y, &FONT_XS, val, c);
}
static void trophy_room_bg(void)
{
    uint32_t i;
    if (!art_draw(THM_UI_TROPHY, 0, 0, 0, 256u, 256u, ART_NONE, 0)) {   /* a pine-panelled trophy wall */
        for (i = 0; i < 240u; i += 20u) {
            box((int32_t)i, 0, 20, 240, i / 20u & 1u ? RGB(70, 44, 30) : RGB(78, 50, 34));
            box((int32_t)i, 0, 1, 240, RGB(50, 32, 22));
        }
    }
    box(0, 0, 240, 34, RGB(34, 22, 18));
}
static void trophy_room(void)
{
    char t[40];
    uint32_t i;
    trophy_room_bg();
    text_c(120, 1, &FONT_B, "TROPHY ROOM", C_AMBER);
    for (i = 0; i < 5u; i++)                      /* the page tabs */
        box(44 + (int32_t)i * 32, 27, 24, 3, i == ui.page ? C_AMBER : RGB(90, 70, 60));
    if (ui.page == 0) {                            /* the awards */
        uint32_t got = popcount(rec.awards) + popcount(rec.awards_hi);
        for (i = 0; i < A_COUNT; i++)
            badge(24 + (int32_t)(i % 7u) * 32, 48 + (int32_t)(i / 7u) * 24, i, has_award(i), i == ui.cursor);
        box(0, 190, 240, 50, mix(C_INK, RGB(0, 0, 0), 120));
        text_c(120, 192, &FONT_XS, AWARDS[ui.cursor % A_COUNT].name, has_award(ui.cursor % A_COUNT) ? C_AMBER : C_FOG);
        text_c(120, 205, &FONT_XS, AWARDS[ui.cursor % A_COUNT].how, C_CREAM);
        t[0] = 0;
        if (AWARDS[ui.cursor % A_COUNT].unlock != 0xFFu) {
            text_set(t, "UNLOCKS ");
            text_cat(t, pv_instrument_name(AWARDS[ui.cursor % A_COUNT].unlock));
        }
        text_c(120, 218, &FONT_XS, t, C_NEON_B);
        int_text((int32_t)got, t);
        text_cat(t, " OF ");
        { char n[8]; int_text(A_COUNT, n); text_cat(t, n); }
        text(4, 227, &FONT_XS, t, C_FOG);
    } else if (ui.page == 1) {                     /* personal bests */
        struct { const char *l; int32_t v; const char *u; } R[10] = {
            {"CONTOUR BOUNCE", rec.best_bounce, " OF 6"}, {"RHYTHM HURDLES", rec.best_hurdles, " OF 12"},
            {"BEST MEAL", rec.best_meal, "%"}, {"LONGEST LIFE", rec.best_days, " DAYS"},
            {"TOP SCORE", rec.best_score, ""}, {"NOTES PLAYED", (int32_t)rec.notes, ""},
            {"MEALS COOKED", rec.meals, ""}, {"GREMLINS POPPED", rec.gremlins, ""},
            {"PETS RAISED", rec.pets, ""}, {"DUET", rec.duet_s / 60, " MIN"}};
        text_c(120, 38, &FONT_XS, "PERSONAL BESTS", C_AMBER);
        for (i = 0; i < 10u; i++) {
            int_text(R[i].v, t);
            text_cat(t, R[i].u);
            row(56 + (int32_t)i * 17, R[i].l, t, C_AMBER);
        }
    } else if (ui.page == 2) {                     /* the hall of fame: past pets, and the one you have now */
        uint32_t now_sc = pet_score(), shown = 0, k = 0, now_done = !pet.hatched;
        text_c(120, 38, &FONT_XS, "HALL OF FAME", C_AMBER);
        while (shown < 9u && (k < rec.hof_n || !now_done)) {
            int now = !now_done && (k >= rec.hof_n || now_sc > rec.hof[k].score);
            const char *nm = now ? pet.name : rec.hof[k].name;
            uint32_t sp = now ? pet.engine : rec.hof[k].species, pe = now ? pet.persona : rec.hof[k].persona,
                     st = now ? pet.stage : rec.hof[k].stage, sc = now ? now_sc : rec.hof[k].score;
            int32_t y = 56 + (int32_t)shown * 19;
            char nb[10];
            uint16_t c = now ? C_NEON_B : C_CREAM;
            (void)sp;
            int_text((int32_t)shown + 1, t);
            text(8, y, &FONT_XS, t, C_FOG);
            for (i = 0; i < 8u && nm[i]; i++) nb[i] = nm[i];
            nb[i] = 0;
            text(26, y, &FONT_XS, nb, c);
            text(86, y, &FONT_XS, st == STAGE_ADULT ? PERSONA[pe % GENRE_COUNT] : st == STAGE_TEEN ? "TEEN" : "BABY",
                 now ? C_NEON_B : C_FOG);
            int_text((int32_t)sc, t);
            if (now) text_cat(t, " NOW");
            text(232 - text_w(&FONT_XS, t), y, &FONT_XS, t, now ? C_NEON_B : C_AMBER);
            if (now) now_done = 1; else k++;
            shown++;
        }
        if (!shown) text_c(120, 110, &FONT_XS, "NO PETS YET", C_FOG);
        text_c(120, 228, &FONT_XS, "A PET JOINS THE HALL AT A FRESH START", C_FOG);
    } else if (ui.page == 4) {                     /* the field guide: the birds you can call */
        text_c(120, 38, &FONT_XS, "THE FIELD GUIDE: CALL THEM AT A WINDOW", C_AMBER);
        for (i = 0; i < 6u; i++) {
            int32_t y = 56 + (int32_t)i * 24;
            int got = rec.birds >> i & 1u;
            text(10, y, &FONT_XS, BIRDS[i].name, got ? C_CREAM : C_FOG);
            if (got) text(220, y, &FONT_XS, "*", C_NEON_B);
            text(18, y + 10, &FONT_XS, rec.musician == 1u && !got ? "? (MUSICIAN MODE: BY EAR)" : BIRDS[i].call,
                 got ? C_NEON_B : RGB(150, 120, 100));
        }
        text_c(120, 214, &FONT_XS, "ANY KEY: ONLY THE SHAPE MATTERS", C_FOG);
        text_c(120, 228, &FONT_XS, "A BREATH OF QUIET BEFORE AND AFTER", C_FOG);
    } else {                                       /* instruments: yours, its voice, voices you've raised */
        text_c(120, 38, &FONT_XS, "WHAT YOUR KEYS PLAY", C_AMBER);
        for (i = 0; i < PV_INSTRUMENTS + 1u; i++) {
            int32_t y = 54 + (int32_t)i * 18;
            uint32_t src = i < PV_INSTRUMENTS ? i : PV_SRC_ITS_VOICE;
            int open = i < PV_INSTRUMENTS ? inst_unlocked(i) : 1;
            if (rec.inst == src) text(4, y, &FONT_XS, ">", C_NEON_B);
            text(14, y, &FONT_XS, i < PV_INSTRUMENTS ? pv_instrument_name(i) : "ITS VOICE", open ? C_CREAM : C_FOG);
            text_set(t, open ? (rec.inst == src ? "PLAYING" : "") : inst_how(i));
            text(232 - text_w(&FONT_XS, t), y, &FONT_XS, t, open ? C_NEON_B : RGB(150, 120, 100));
        }
        t[0] = 0;
        for (i = 0; i < ENGINE_COUNT; i++)
            if (rec.species_adult >> i & 1u) { if (t[0]) text_cat(t, " "); text_cat(t, SPECIES[i]); }
        text_c(120, 202, &FONT_XS, t[0] ? "VOICES YOU'VE RAISED:" : "RAISE AN ADULT TO PLAY ITS VOICE", C_FOG);
        text_c(120, 214, &FONT_XS, t, C_AMBER);
        text_c(120, 228, &FONT_XS, "SEL + PRESETS: CHOOSE", C_FOG);
    }
}

static void settings_screen(void)
{
    static const char *const LABEL[SET_COUNT] = {"SANDBOX MODE", "PET TIME", "THEME", "MUSICIAN MODE", "MIX HELPER",
                                                 "LARGE TEXT", "CALM MOTION", "CUE VOLUME", "PREVIEW: SICKNESS", "PREVIEW: ADULT", "ERASE EVERYTHING"};
    static const char *const ABOUT[SET_COUNT] = {"ON: THE PREVIEWS BELOW, AND SEL + PLAY", "HOW LONG A PET-HOUR LASTS",
                                                 "HOW IT'S DRAWN (THEME PACKS)", "SOFT: ONLY HOME'S KEYS. DARK: NONE",
                                                 "A GENTLE COMPRESSOR, A SOFTER TOP,", "BIGGER WORDS AT THE BOTTOM",
                                                 "NO SPARKLES, NODS OR FLICKERING", "CHIMES, TAPS AND THEIR CHATTER",
                                                 "TRY ITS METAL STAGES",
                                                 "HEAR AN ADULT'S MUSIC", "THE PET, AWARDS, BESTS, HALL OF FAME"};
    static const char *const ABOUT2[SET_COUNT] = {"MAKES THINGS HAPPEN. AWARDS WAIT", "TEEN AT 16 HOURS, ADULT AT 40",
                                                  "ALSO SEL + SELECT, ANY TIME", "PLAY BY EAR (A BONUS IN BOUNCE)",
                                                  "AND AN EVENER: IT AND YOU, EVEN", "(KNOBS ZOOM WHILE YOU TURN THEM)",
                                                  "(THE MUSIC IS THE SAME)", "(NOT THE MUSIC: MASTER IS THAT)",
                                                  "(IT STAYS WHERE YOU LEAVE IT)",
                                                  "(BACK TO ITS OWN WHEN SANDBOX IS OFF)",
                                                  "AND SETTINGS. TURN SELECT, THEN EDIT"};
    uint32_t i, n = set_count(), cur = set_row(ui.cursor), top = ui.cursor > 7u ? ui.cursor - 7u : 0u;   /* 8 rows show: it scrolls */
    int armed = ui.erase_armed && (int32_t)(ui.now - ui.erase_armed) < 0;
    char t[28];
    trophy_room_bg();
    text_c(120, 1, &FONT_B, "SETTINGS", C_AMBER);
    if (top) text_c(120, 18, &FONT_XS, "^", C_FOG);
    if (n > top + 8u) text_c(120, 160, &FONT_XS, "v", C_FOG);
    for (i = top; i < n && i < top + 8u; i++) {
        uint32_t id = set_row(i);
        int32_t y = 30 + (int32_t)(i - top) * 16;
        int sel = id == cur;
        if (id == SET_SANDBOX) text_set(t, rec.sandbox ? "ON" : "OFF");
        else if (id == SET_PACE) text_set(t, rec.pace == 0u ? "QUICK" : rec.pace == 1u ? "RELAXED" : "REAL TIME");
        else if (id == SET_THEME) text_set(t, art_name(pet.theme));
        else if (id == SET_SICK) { int_text(pet.sickness, t); text_cat(t, "%"); }
        else if (id == SET_ADULT) text_set(t, pet.stage == STAGE_ADULT ? PERSONA[pet.persona] : PERSONA[ui.persona_preview]);
        else if (id == SET_MUSICIAN) text_set(t, rec.musician == 1u ? "DARK" : rec.musician == 2u ? "SOFT" : "OFF");
        else if (id == SET_MIX) text_set(t, rec.mixhelp ? "ON" : "OFF");
        else if (id == SET_BIG) text_set(t, rec.big_text ? "ON" : "OFF");
        else if (id == SET_CALM) text_set(t, rec.calm ? "ON" : "OFF");
        else if (id == SET_CUES) text_set(t, CUE_NAME[rec.cues & 3u]);
        else text_set(t, armed ? "PRESS EDIT" : "");
        if (sel) box(4, y - 3, 232, 16, id == SET_ERASE && armed ? RGB(110, 20, 30) : RGB(60, 40, 30));
        text(12, y, &FONT_XS, LABEL[id], id == SET_ERASE ? RGB(240, 110, 100) : sel ? C_AMBER : C_CREAM);
        text(228 - text_w(&FONT_XS, t), y, &FONT_XS, t, (id == SET_SANDBOX && rec.sandbox) || id == SET_ERASE ? C_NEON_P : C_NEON_B);
    }
    box(0, 168, 240, 72, mix(C_INK, RGB(0, 0, 0), 120));
    text_c(120, 172, &FONT_XS, cur == SET_ERASE && armed ? "SURE? EDIT ERASES IT ALL, NOW" : ABOUT[cur], C_CREAM);
    text_c(120, 186, &FONT_XS, cur == SET_ERASE && armed ? "(ANY OTHER KNOB: KEEP IT ALL)" : ABOUT2[cur], C_CREAM);
    text_c(120, 210, &FONT_XS, "PRESETS: WHICH  SELECT: CHANGE", C_FOG);
    text_c(120, 224, &FONT_XS, "HOME OR GLO: BACK   SEL + GLO: SOUNDS", C_FOG);
}

static void sound_screen(void)           /* your sounds: one Preset DNA, knob by knob */
{
    uint32_t e = snd_slot / PV_PRESETS, p = snd_slot % PV_PRESETS, i, cur = ui.cursor;
    int armed = snd_armed && (int32_t)(ui.now - snd_armed) < 0, edited = snd_edited_now();
    char t[32];
    trophy_room_bg();
    text_c(120, 1, &FONT_B, "YOUR SOUNDS", C_AMBER);
    for (i = 0; i < SND_ROWS; i++) {
        int32_t y = 25 + (int32_t)i * 12;
        int sel = i == cur;
        if (sel) box(4, y - 2, 232, 12, i == SND_ROWS - 1u && armed ? RGB(110, 20, 30) : RGB(60, 40, 30));
        if (i == 0u) {
            text_set(t, snd_slot == MIX_SLOT ? "THE MIX" : SPECIES[e]);
            text(10, y, &FONT_XS, t, sel ? C_AMBER : C_CREAM);
            text_set(t, snd_slot == MIX_SLOT ? (rec.mixhelp ? "HELPER ON" : "HELPER OFF: LIMITER ONLY")
                                             : pv_preset_name(e, p));
            if (edited) text_cat(t, " *");
            text(228 - text_w(&FONT_XS, t), y, &FONT_XS, t, edited ? C_NEON_P : C_NEON_B);
        } else if (i <= PV_K_COUNT) {
            uint32_t v = snd_knob(i - 1u), w = v * 90u / 127u;
            text(10, y, &FONT_XS, snd_knob_name(i - 1u), sel ? C_AMBER : C_CREAM);
            box(110, y + 1, 92, 6, RGB(40, 30, 50));
            box(111, y + 2, (int32_t)w, 4, sel ? C_AMBER : C_NEON_B);
            int_text((int32_t)v, t);
            text(228 - text_w(&FONT_XS, t), y, &FONT_XS, t, C_FOG);
        } else {
            text(10, y, &FONT_XS, snd_slot == MIX_SLOT ? "REVERT TO THE DEFAULT MIX" : "REVERT TO THE PRESET",
                 edited ? RGB(240, 110, 100) : C_FOG);
            if (armed) text(228 - text_w(&FONT_XS, "PRESS EDIT"), y, &FONT_XS, "PRESS EDIT", C_NEON_P);
        }
    }
    box(0, 172, 240, 68, mix(C_INK, RGB(0, 0, 0), 120));
    text_c(120, 176, &FONT_XS, cur == 0u ? "TURN SELECT: ANOTHER SOUND, OR THE MIX" :
           cur == SND_ROWS - 1u ? (armed ? "SURE? EDIT: BACK TO AS IT WAS MADE" : "TURN SELECT, THEN EDIT") :
           "TURN SELECT (SEL HELD: FINELY)", C_CREAM);
    text_c(120, 189, &FONT_XS, snd_slot == MIX_SLOT ? "THE WHOLE MIX: THE PET, YOU, THE DRUMS"
                                                  : "YOUR KEYS PLAY IT. THE PET SINGS IT TOO", C_CREAM);
    text_c(120, 210, &FONT_XS, "PRESETS: WHICH  SELECT: CHANGE", C_FOG);
    text_c(120, 224, &FONT_XS, "HOME OR GLO: BACK, KEPT", C_FOG);
}

/* ------------------------------------------------------------------ the frame --- */
static void draw(void)
{
    uint32_t strip;
    critter_t res, vis;
    uint32_t persona = pet.stage == STAGE_ADULT ? pet.persona : ui.persona_preview;
    uint32_t room = ui.mode == MODE_HATCH ? 0u : pet.room;
    float sq = ui.squash * (pet.engine == ENGINE_THUMP_DRUM ? 1.0f : 0.35f);
    res.species = ui.mode == MODE_HATCH ? ui.egg : pet.engine;
    res.preset = ui.mode == MODE_HATCH ? ui.egg_preset : pet.preset;
    res.metal = ui.mode == MODE_HATCH ? 0u : pet_metal_stage(pet.sickness);
    res.persona = persona;
    res.mouth = pv_mouth() * 1.6f > 1.0f ? 1.0f : pv_mouth() * 1.6f;
    res.asleep = ui.mode == MODE_SLEEP;
    res.egg = ui.mode == MODE_HATCH;
    res.angry = ui.mode == MODE_TANTRUM;
    res.stage = pet.stage;
    res.face = ui.mode == MODE_HATCH ? FACE_CONTENT : face_now();
    res.tear = res.face == FACE_SAD && pet.happiness < 20u;
    res.look = ui.mode == MODE_HATCH ? 0u : LOOKS[pet.fur_look % 6u];
    res.fx = ui.visitor ? GFX_DUO_RES_FOOT_X : GFX_FOOT_X;
    res.fy = GFX_FOOT_Y - (ui.mode == MODE_HURDLE ? (int32_t)(ui.jump * (24 - ui.jump)) / 4 : 0);
    if (ui.mode == MODE_TANTRUM) res.fx += (int32_t)(hash(ui.anim) % 7u) - 3;
    res.sx = 1.0f + ui.inflate + sq * 0.25f;
    res.sy = 1.0f + ui.inflate * 0.6f - sq * 0.3f + ui.stretch * 0.4f + 0.02f * fm_sinf((float)ui.anim * 0.08f);   /* breathing */
    vis = res;
    vis.species = ui.visitor ? ui.visitor - 1u : 0u;
    vis.preset = 0;
    vis.metal = 0;
    vis.persona = GENRE_NONE;
    vis.asleep = 0;
    vis.egg = 0;
    vis.angry = 0;
    vis.stage = STAGE_BABY;
    vis.face = ui.door > 0.5f ? FACE_SURPRISE : ui.keys ? FACE_LISTEN : FACE_HAPPY;   /* a friend over is glad to be */
    vis.tear = 0;
    vis.look = ui.visitor ? LOOKS[rec.friend_look[(ui.visitor - 1u) & 3u] % 6u] : 0u;
    vis.fx = GFX_DUO_VIS_FOOT_X;
    vis.fy = GFX_DUO_VIS_FOOT_Y;
    vis.sx = 0.7f + (ui.visitor == ENGINE_THUMP_DRUM + 1u ? sq * 0.2f : 0.0f);
    vis.sy = 0.7f - (ui.visitor == ENGINE_THUMP_DRUM + 1u ? sq * 0.25f : 0.0f);
    vis.mouth = pv_vis_mouth() * 1.6f > 1.0f ? 1.0f : pv_vis_mouth() * 1.6f;
    res.sy -= 0.06f * ui.bob;                       /* a nod for each note you play: it's listening */
    if (ui.mode == MODE_WALK) res.fx += (int32_t)ui.lean;          /* wandering: leaning out toward the trees */
    if ((int32_t)(ui.now - ui.tiptoe_until) < 0 && (ui.mode == MODE_HOME || ui.mode == MODE_WALK)) {   /* up on its tiptoes */
        res.fy -= 4;
        res.sy += 0.05f;
    }
    if (!ui.visitor && ui.mode != MODE_HATCH) res.fx += (int32_t)ui.wander;   /* it wanders about */
    for (strip = 0; strip < GFX_STRIP_COUNT; strip++) {
        sy = (int32_t)(strip * STRIP_H);
        cv_begin(240, STRIP_H, C_BLACK);
        if (ui.mode == MODE_TROPHY || ui.mode == MODE_SETTINGS || ui.mode == MODE_SOUND) {
            if (ui.mode == MODE_TROPHY) trophy_room();   /* (the screen reader says the page; no caption over it) */
            else if (ui.mode == MODE_SOUND) sound_screen();
            else settings_screen();
            cv_blit(0, (uint32_t)sy);
            continue;
        }
        if (sy < GFX_HORIZON_Y && !art_draw(ROOM_WALL[room], ui.anim / 24u, 0, 0, 256u, 256u, ART_NONE, 0)) wall(room);
        if (sy + STRIP_H > GFX_HORIZON_Y && !art_draw(ROOM_FLOOR[room], ui.anim / 24u, 0, GFX_HORIZON_Y, 256u, 256u, ART_NONE, 0)) {
            floor_base(room);
            floor_(room);
        }
        art_draw(ROOM_PROP[room], 0, GFX_CORNER_L_X, GFX_HORIZON_Y - 1, 256u, 256u, ART_NONE, 0);
        if (ui.mode != MODE_HATCH) weather_draw();
        if (ui.ev && ui.mode == MODE_HOME) event_draw();
        if (ui.visitor && ui.mode != MODE_HATCH) critter(&vis);
        if (ui.mode != MODE_HATCH && ui.diner < 0.5f && rec.inst != PV_SRC_ITS_VOICE) speaker();
        critter(&res);
        if (ui.mode != MODE_HATCH) flying_notes(res.fx, res.fy - (int32_t)(56.0f * res.sy));
        if (ui.mode == MODE_HOME || ui.mode == MODE_WALK || ui.mode == MODE_SANDWICH)
            sparkles(res.fx, res.fy - (int32_t)(90.0f * res.sy));
        if (ui.mode == MODE_WALK) walk_ui();
        if (ui.mode == MODE_CLOCK) clock_ui();
        if (ui.mode == MODE_SANDWICH) sandwich_ui(res.fx, res.fy - (int32_t)(118.0f * res.sy));
        if (ui.mode == MODE_HOME) for (int32_t g = 0; g < (int32_t)ui.gremlins; g++) gremlin(g);   /* in front of it all */
        if (ui.mode == MODE_HOME) {                 /* talking: a little bubble by its head */
            if ((int32_t)(ui.now - ui.said_until[0]) < 0)
                talk_bubble(res.fx + (int32_t)(40.0f * res.sx), res.fy - (int32_t)(100.0f * res.sy), ui.said[0]);
            if (ui.jam == JAM_TRADE && ui.ph_n && (int32_t)(ui.now - ui.said_until[0]) >= 0)   /* listening */
                talk_bubble(res.fx + (int32_t)(40.0f * res.sx), res.fy - (int32_t)(100.0f * res.sy), 1);
            if (ui.visitor && (int32_t)(ui.now - ui.said_until[1]) < 0)
                talk_bubble(vis.fx + 24, vis.fy - 72, ui.said[1]);
        }
        if (ui.diner > 0.02f) diner_overlay();
        if (ui.mode == MODE_FEED) bubble();
        if (ui.mode == MODE_BOUNCE) bounce_ui();
        if (ui.mode == MODE_HURDLE) hurdles_ui();
        if (ui.mode == MODE_TANTRUM) tantrum_ui();
        if (seq.st_singing && ui.mode == MODE_HOME) bulb(ui.visitor ? 112 : GFX_BULB_X, GFX_BULB_Y - 30);
        if (ui.mode == MODE_HATCH) hatch_panel();
        else if (ui.msg_until) caption();
        else if (ui.hint[0][0]) hint_band();
        hud();
        chord_badge();
        if (rec.sandbox && ui.mode != MODE_HATCH) {  /* Sandbox mode: a tag under the HUD */
            box(2, 22, 50, 13, RGB(60, 20, 50));
            text(5, 21, &FONT_XS, "SANDBOX", C_NEON_P);
        }

        cv_blit(0, (uint32_t)sy);
    }
}
