/*
 * pet_gfx.h - 240x240 screen map + strip renderer API for Synthagotchi.
 *
 * Coordinate system: origin top-left, x right, y down, pixels, inclusive
 * top-left / exclusive bottom-right (x .. x+w-1).
 *
 * Rendering model:
 *   - The screen is drawn as 6 horizontal strips of 240 x 40 RGB565 on
 *     fm1-base's canvas (gfx.c cv_begin / cv_blit): app/pet_draw.h.
 *   - Today every shape is procedural (spans, discs). The paper-doll
 *     sprites planned for later are 4bpp indexed + 16-colour palettes,
 *     so fur colours, metal stages and rooms stay palette swaps.
 *
 *   y   0 +--------------------------------------------+  strip 0
 *        | HUD 240x20 (overlays wall)                 |
 *    20 |                                            |
 *       |  WALL  240x160  (16x16 tiles, 15x10)       |  strips 0-3
 *       |   window  door  bubble  creature head      |
 *   160 +============ horizon / seam =================+
 *       |  FLOOR 240x80 (procedural scanlines)       |  strips 4-5
 *       |   creature feet @ y=180, gremlins, diner   |
 *   240 +--------------------------------------------+
 */
#ifndef PET_GFX_H
#define PET_GFX_H

#include <stdint.h>
#include "pet_config.h"
#include "pet_types.h"
#include "pet_music.h"

/* --------------------------------------------------------------------- */
/* Basic types                                                           */
/* --------------------------------------------------------------------- */
typedef struct { int16_t x, y; uint16_t w, h; } PetRect;
typedef struct { int16_t x, y; } PetPoint;

#define PET_RECT(X, Y, W, H) { (X), (Y), (W), (H) }

/* 4bpp packed sprite, two pixels per byte, high nibble = left pixel,
 * rows padded to whole bytes. Index 0 is transparent. */
typedef struct {
    const uint8_t *px;
    uint8_t        w, h;
} PetSprite4;

/* 16 RGB565 colours in native order; the strip blitter byte-swaps once
 * when writing the DMA buffer. */
typedef struct { uint16_t c[16]; } PetPalette;

/* --------------------------------------------------------------------- */
/* Screen, strips, regions                                               */
/* --------------------------------------------------------------------- */
#define GFX_W              PET_LCD_W                 /* 240 */
#define GFX_H              PET_LCD_H                 /* 240 */
#define GFX_STRIP_H        PET_GFX_STRIP_H           /* 40  */
#define GFX_STRIP_COUNT    (GFX_H / GFX_STRIP_H)     /* 6   */
#define GFX_STRIP_BYTES    (GFX_W * GFX_STRIP_H * 2) /* 19,200 */

/* Top HUD (drawn last, over the wall) */
#define GFX_HUD_X          0
#define GFX_HUD_Y          0
#define GFX_HUD_W          240
#define GFX_HUD_H          20
/*   four 16x16 stat icons: hunger, happiness, cleanliness, metal level */
#define GFX_HUD_ICON_Y     2
#define GFX_HUD_ICON_SZ    16
#define GFX_HUD_ICON_X(i)  (4 + (i) * 20)            /* 4, 24, 44, 64  */
/*   key & mode of the day label, 8x16 font, up to 8 chars ("F# DOR")  */
#define GFX_HUD_KEY_X      148
#define GFX_HUD_KEY_Y      2
#define GFX_HUD_KEY_W      64
#define GFX_HUD_KEY_H      16
/*   musician-mode badge (ear icon when LED hints are off)             */
#define GFX_HUD_BADGE_X    220
#define GFX_HUD_BADGE_Y    2

/* Wall: top 160 px, 16x16 tiles (15 x 10) */
#define GFX_WALL_X         0
#define GFX_WALL_Y         0
#define GFX_WALL_W         240
#define GFX_WALL_H         160
#define GFX_WALL_TILE      16

/* Floor: bottom 80 px, procedural scanline styles */
#define GFX_HORIZON_Y      160
#define GFX_FLOOR_X        0
#define GFX_FLOOR_Y        GFX_HORIZON_Y
#define GFX_FLOOR_W        240
#define GFX_FLOOR_H        80

/* Room furniture on the wall */
#define GFX_WINDOW_X       20      /* misty pines / rain streaks / moon   */
#define GFX_WINDOW_Y       36
#define GFX_WINDOW_W       72
#define GFX_WINDOW_H       60
#define GFX_DOOR_X         168     /* wiggles on visitor doorbell         */
#define GFX_DOOR_Y         64
#define GFX_DOOR_W         48
#define GFX_DOOR_H         96      /* bottom edge sits on the horizon     */

/* One 32x32 corner prop per room (lamp, jukebox, amp, stoplight ...).
 * Bottom edge sits on the horizon. Left slot is default because the
 * door occupies the right side. */
#define GFX_CORNER_SZ      32
#define GFX_CORNER_L_X     8
#define GFX_CORNER_R_X     200
#define GFX_CORNER_Y       (GFX_HORIZON_Y - GFX_CORNER_SZ)   /* 128 */

/* Thought bubble (cravings: shows a mode-"food" 16x16 icon) and the
 * "Strike of Inspiration" lightbulb next to the head */
#define GFX_BUBBLE_X       156
#define GFX_BUBBLE_Y       22
#define GFX_BUBBLE_W       72
#define GFX_BUBBLE_H       38
#define GFX_BULB_X         150
#define GFX_BULB_Y         62
#define GFX_BULB_SZ        16

/* Floor play areas */
#define GFX_GREMLIN_ZONE_X 8       /* Static Gremlins wander here (16x16) */
#define GFX_GREMLIN_ZONE_Y 184
#define GFX_GREMLIN_ZONE_W 224
#define GFX_GREMLIN_ZONE_H 48
#define GFX_CAPTION_X      0       /* toast line: "Savory Dorian pie!"   */
#define GFX_CAPTION_Y      214
#define GFX_CAPTION_W      240
#define GFX_CAPTION_H      24

/* --------------------------------------------------------------------- */
/* Creature: one 96x96 4bpp adult base sprite (4,608 B) per species.     */
/* All anchors are offsets from the FOOT anchor so squash & stretch is   */
/* one multiply per anchor (see pet_gfx_anchor()).                       */
/* --------------------------------------------------------------------- */
#define GFX_CRITTER_W      96
#define GFX_CRITTER_H      96
#define GFX_FOOT_X         120     /* solo pose: centred, feet in floor  */
#define GFX_FOOT_Y         180
/* neutral body box = foot - (48, 96) -> (72,84)..(168,180) */
#define GFX_CRITTER_BOX_X  (GFX_FOOT_X - GFX_CRITTER_W / 2)
#define GFX_CRITTER_BOX_Y  (GFX_FOOT_Y - GFX_CRITTER_H)

/* Googly eyes rest ON TOP of the body (procedural circles) */
#define GFX_EYE_DX         16      /* +- from centre line                 */
#define GFX_EYE_DY         (-96)   /* eye centres at y = 84               */
#define GFX_EYE_R          11      /* sclera radius                       */
#define GFX_PUPIL_R        5
#define GFX_PUPIL_TRAVEL   5       /* max pupil offset (encoder tracking) */

/* Singing-O mouth (procedural ellipse). Top lip is fixed; height follows
 * the voice's amplitude envelope (0..255 -> MIN..MAX). */
#define GFX_MOUTH_DY_TOP   (-58)   /* top lip at y = 122                  */
#define GFX_MOUTH_W        30
#define GFX_MOUTH_H_MIN    6
#define GFX_MOUTH_H_MAX    42      /* bottom lip max y = 164              */

/* Squash & stretch limits (Q8: 256 = 1.0) */
#define GFX_SCALE_ONE      256
#define GFX_SCALE_MIN      179     /* 0.70: Thump's kick squash           */
#define GFX_SCALE_MAX      333     /* 1.30: Bellows' filter inflation     */

/* Paper-doll prop slots. 16x16 or 24x24 4bpp overlays, positioned by
 * their PIVOT (see PetPropPivot) at the slot anchor. Mirrored slots draw
 * the same bitmap twice (glasses, headphone cups, cape wings) to halve
 * flash use. */
typedef enum {
    PROP_SLOT_HEAD_TOP = 0,  /* pillbox, porkpie, pompadour, Saturn crown */
    PROP_SLOT_EYE_L,         /* horn-rims, visor-shades, corpse paint (L) */
    PROP_SLOT_EYE_R,         /*   ... mirrored                            */
    PROP_SLOT_EAR_L,         /* headphone cups                            */
    PROP_SLOT_EAR_R,
    PROP_SLOT_MOUTH,         /* harmonica neck-rack (rides top lip)       */
    PROP_SLOT_CHIN,          /* soul patch, bow tie (rides bottom lip)    */
    PROP_SLOT_HAND_L,        /* spiked bracer, handheld brick             */
    PROP_SLOT_HAND_R,        /* chrome mic, bracer                        */
    PROP_SLOT_BACK_L,        /* bat-wing cape (drawn BEHIND the body)     */
    PROP_SLOT_BACK_R,
    PROP_SLOT_FLOOR,         /* mini amp stack, pyramid lamp, tape obelisk*/
    PROP_SLOT_COUNT
} PetPropSlot;

typedef enum {
    PIVOT_BOTTOM_CENTER = 0,
    PIVOT_CENTER,
    PIVOT_TOP_CENTER,
    PIVOT_BOTTOM_LEFT
} PetPropPivot;

typedef struct {
    int8_t  dx, dy;        /* offset from foot anchor at scale 1.0      */
    uint8_t pivot;         /* PetPropPivot                              */
    uint8_t layer;         /* 0 = behind body, 1 = over body, 2 = over eyes */
    uint8_t mirror;        /* 1 = draw h-flipped (right-hand twin)      */
} PetPropAnchor;

/* Neutral-pose anchors, foot-relative. Absolute values at solo pose are
 * shown for the wireframe. */
#define GFX_PROP_ANCHORS_INIT {                                              \
    /* HEAD_TOP (120, 72) */ {   0, -108, PIVOT_BOTTOM_CENTER, 2, 0 },       \
    /* EYE_L    (104, 84) */ { -16,  -96, PIVOT_CENTER,        2, 0 },       \
    /* EYE_R    (136, 84) */ {  16,  -96, PIVOT_CENTER,        2, 1 },       \
    /* EAR_L    ( 76, 92) */ { -44,  -88, PIVOT_CENTER,        1, 0 },       \
    /* EAR_R    (164, 92) */ {  44,  -88, PIVOT_CENTER,        1, 1 },       \
    /* MOUTH    (120,122) */ {   0,  -58, PIVOT_CENTER,        1, 0 },       \
    /* CHIN  (dyn, bottom lip + 2) */ { 0, -14, PIVOT_TOP_CENTER, 1, 0 },    \
    /* HAND_L   ( 68,140) */ { -52,  -40, PIVOT_CENTER,        1, 0 },       \
    /* HAND_R   (172,140) */ {  52,  -40, PIVOT_CENTER,        1, 1 },       \
    /* BACK_L   ( 72,120) */ { -48,  -60, PIVOT_CENTER,        0, 0 },       \
    /* BACK_R   (168,120) */ {  48,  -60, PIVOT_CENTER,        0, 1 },       \
    /* FLOOR    (180,180) */ {  60,    0, PIVOT_BOTTOM_LEFT,   0, 0 },       \
}

/* Transform a foot-relative anchor by squash & stretch (Q8). */
static inline PetPoint pet_gfx_anchor(PetPoint foot, int8_t dx, int8_t dy,
                                      uint16_t sx_q8, uint16_t sy_q8)
{
    PetPoint p;
    p.x = (int16_t)(foot.x + (((int32_t)dx * (int32_t)sx_q8) >> 8));
    p.y = (int16_t)(foot.y + (((int32_t)dy * (int32_t)sy_q8) >> 8));
    return p;
}

/* Mouth height in px from a 0..255 envelope level. */
static inline uint8_t pet_gfx_mouth_h(uint8_t env)
{
    return (uint8_t)(GFX_MOUTH_H_MIN +
        (((uint16_t)env * (GFX_MOUTH_H_MAX - GFX_MOUTH_H_MIN)) >> 8));
}

/* --------------------------------------------------------------------- */
/* Visitors & Corner Diner Booth                                         */
/* --------------------------------------------------------------------- */
/* Two-creature staging (visitor present, no diner) */
#define GFX_DUO_RES_FOOT_X     88
#define GFX_DUO_VIS_FOOT_X     180
#define GFX_DUO_VIS_FOOT_Y     182
#define GFX_VISITOR_SCALE_Q8   192   /* 0.75 */

/* Diner overlay slides up from y=240 to GFX_DINER_Y; creatures stand
 * BEHIND the counter so their lower bodies are hidden. */
#define GFX_DINER_X            0
#define GFX_DINER_Y            168
#define GFX_DINER_W            240
#define GFX_DINER_H            72
#define GFX_DINER_TOP_H        10    /* counter-top band (168..177)      */
#define GFX_MUG_SZ             24
#define GFX_MUG_RES_X          28    /* resident's mug                   */
#define GFX_MUG_VIS_X          188   /* visitor's mug                    */
#define GFX_MUG_Y              (GFX_DINER_Y - GFX_MUG_SZ)   /* 144        */
#define GFX_STEAM_DY           32    /* steam column above each mug      */
#define GFX_PIE_X              108   /* slice of modal pie, centre       */
#define GFX_PIE_Y              146
#define GFX_PIE_SZ             24

/* Compile-time layout checks */
PET_STATIC_ASSERT(GFX_H % GFX_STRIP_H == 0,           strips_divide_screen);
PET_STATIC_ASSERT(GFX_HORIZON_Y % GFX_STRIP_H == 0,   seam_on_strip_edge);
PET_STATIC_ASSERT(GFX_WALL_H + GFX_FLOOR_H == GFX_H,  wall_floor_split);
PET_STATIC_ASSERT(GFX_WALL_W % GFX_WALL_TILE == 0,    wall_tiles_fit);
PET_STATIC_ASSERT(GFX_DOOR_Y + GFX_DOOR_H == GFX_HORIZON_Y, door_on_floor);
PET_STATIC_ASSERT(GFX_FOOT_Y + GFX_MOUTH_DY_TOP + GFX_MOUTH_H_MAX
                  < GFX_FOOT_Y,                       mouth_inside_body);
PET_STATIC_ASSERT(GFX_DINER_Y + GFX_DINER_H == GFX_H, diner_to_bottom);
PET_STATIC_ASSERT(GFX_BUBBLE_Y + GFX_BUBBLE_H <= GFX_DOOR_Y, bubble_above_door);
PET_STATIC_ASSERT(GFX_HUD_KEY_X + GFX_HUD_KEY_W <= GFX_HUD_BADGE_X, hud_fits);

#endif /* PET_GFX_H */
