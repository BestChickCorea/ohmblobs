/* SPDX-License-Identifier: MPL-2.0 */
/* Theme packs at run time: the art in the resource region (fm1-base plat_res; tools/theme_pack.py made it from
 * themes/), read in place. Included by pet_draw.h (static, the unity build: cv_pset and the strip's `sy` in scope).
 *
 *   art_init()                 find the packs: the region's, then the theme slot's (none: everything stays a placeholder)
 *   art_count(), art_name(i)   pack 0 is the placeholders (no data); packs 1.. are themes/
 *   art_select(i)              the pack drawn from
 *   art_has(id)                1: the pack has this sprite
 *   art_draw(id, ...)          draws it, 1; or 0 when the pack hasn't it, and the caller draws its placeholder
 *   art_chain(ids, n, ...)     the first of ids the pack has (a species' own, then the shared one): its id, or 0
 *   art_pick(ids, n)           ... which one that would be, without drawing
 *   art_point(id, frame, which, ...)   where the drawing's marker dot `which` lands on the screen (ART_P_*: its eyes,
 *                              mouth, head, chin, hand, back), drawn as art_draw would: 1, or 0 when it has no dot
 */
#include "theme_ids.h"

typedef struct { uint32_t magic; uint16_t version, npacks; uint32_t rsv; } thm_head_t;
typedef struct { char name[20]; uint16_t n, pad; uint32_t off, rsv; } thm_pack_t;
typedef struct {
    uint32_t id;
    uint16_t w, h;
    uint8_t frames, flags;
    uint16_t npal;
    int16_t px, py;
    uint32_t pal, rows, mask, pts;
} thm_sprite_t;
PET_STATIC_ASSERT(sizeof(thm_sprite_t) == 32, thm_sprite_is_32_bytes);

enum { ART_P_EYE_L, ART_P_EYE_R, ART_P_MOUTH, ART_P_HEAD, ART_P_CHIN, ART_P_HAND, ART_P_BACK, ART_NPTS = 8 };
#define ART_NOPT (-32768)

#define ART_TINT 1u
#define ART_NONE (-1)
#define ART_MAX_PACKS 8u                 /* the built-in packs and the one you sent (the theme slot) */

typedef struct {                          /* a pack: where its blob is (the region, or the theme slot) and its table */
    const uint8_t *base;
    uint32_t len;
    const thm_pack_t *k;
} art_pack_t;
static art_pack_t art_packs[ART_MAX_PACKS];
static uint32_t art_npacks, art_cur, art_user;   /* art_user: the theme slot's pack's number, 0 none */
static const uint8_t *art_base;          /* the selected pack's blob, and its end: every read stays inside */
static uint32_t art_len;
static const thm_sprite_t *art_sp;
static uint32_t art_nsp;

static int art_in(uint32_t off, uint32_t n, uint32_t len) { return off <= len && n <= len - off; }

/* a blob's packs into art_packs. deep: a file sent from a computer, so every sprite's every table is checked to lie
 * inside it (the region is the firmware's own build, checked by fm1-base) */
static void art_add(const uint8_t *p, uint32_t len, int deep)
{
    const thm_head_t *h = (const thm_head_t *)(const void *)p;
    uint32_t i, j, f;
    if (!p || len < sizeof *h || h->magic != 0x314D4854u || h->version != 2u) return;   /* "THM1" */
    if (!art_in(sizeof *h, (uint32_t)h->npacks * sizeof(thm_pack_t), len)) return;
    for (i = 0; i < h->npacks && art_npacks < ART_MAX_PACKS; i++) {
        const thm_pack_t *k = (const thm_pack_t *)(const void *)(p + sizeof *h) + i;
        int ok = (k->off & 3u) == 0u && art_in(k->off, (uint32_t)k->n * sizeof(thm_sprite_t), len);
        for (j = 0; ok && deep && j < k->n; j++) {
            const thm_sprite_t *sp = (const thm_sprite_t *)(const void *)(p + k->off) + j;
            uint32_t nrows = (uint32_t)sp->frames * sp->h;
            ok = sp->w >= 1u && sp->w <= 240u && sp->h >= 1u && sp->h <= 240u && sp->frames >= 1u && sp->frames <= 32u &&
                 sp->npal >= 1u && sp->npal <= 256u && !(sp->pal & 1u) && !(sp->rows & 3u) && !(sp->pts & 3u) &&
                 art_in(sp->pal, 2u * sp->npal, len) && art_in(sp->mask, (sp->npal + 7u) / 8u, len) &&
                 art_in(sp->rows, 4u * nrows, len) && (!sp->pts || art_in(sp->pts, sp->frames * 32u, len));
            for (f = 0; ok && f < nrows; f++)   /* each row starts inside (the decoder stops at the end) */
                ok = ((const uint32_t *)(const void *)(p + sp->rows))[f] < len;
        }
        if (!ok) continue;
        art_packs[art_npacks].base = p;
        art_packs[art_npacks].len = len;
        art_packs[art_npacks].k = k;
        art_npacks++;
    }
}

static void art_init(void)               /* the built-in packs (the region), then the theme slot's (app_user_theme) */
{
    uint32_t len = 0;
    const uint8_t *p = plat_res(&len);
    art_npacks = 0;
    art_user = 0;
    art_add(p, len, 0);
    p = app_user_theme(&len);
    if (p) {
        uint32_t before = art_npacks;
        art_add(p, len, 1);
        if (art_npacks > before) art_user = art_npacks;   /* (its number: packs count from 1) */
    }
}

static uint32_t art_count(void) { return art_npacks + 1u; }

static const char *art_name(uint32_t i)
{
    static char n[21];
    uint32_t j;
    if (i == 0 || i > art_npacks) return "PLACEHOLDERS";
    for (j = 0; j < 20u && art_packs[i - 1u].k->name[j]; j++) {
        char c = art_packs[i - 1u].k->name[j];
        n[j] = c >= 'a' && c <= 'z' ? (char)(c - 32) : c < 32 || c > 126 ? '?' : c;   /* (a name from a file: printable) */
    }
    n[j] = 0;
    return n;
}

static void art_select(uint32_t i)
{
    const art_pack_t *a;
    art_cur = i <= art_npacks ? i : 0u;
    art_sp = 0;
    art_nsp = 0;
    art_base = 0;
    art_len = 0;
    if (!art_cur) return;
    a = &art_packs[art_cur - 1u];
    art_base = a->base;
    art_len = a->len;
    art_sp = (const thm_sprite_t *)(const void *)(a->base + a->k->off);
    art_nsp = a->k->n;
}

static const thm_sprite_t *art_find(uint32_t id)   /* sorted by id: a binary search */
{
    uint32_t lo = 0, hi = art_nsp;
    while (lo < hi) {
        uint32_t m = (lo + hi) >> 1;
        if (art_sp[m].id == id) return &art_sp[m];
        if (art_sp[m].id < id) lo = m + 1u;
        else hi = m;
    }
    return 0;
}

static int art_has(uint32_t id) { return art_find(id) != 0; }

static uint16_t art_tint(uint16_t c, uint16_t fur)     /* a grey pixel in the fur's colour, as light or dark as it */
{
    uint32_t g = (c >> 5) & 63u, k = g * 4u;            /* the grey's level, 0..252 (green has the most bits) */
    uint32_t r = ((fur >> 11) * k) / 196u, gg = (((fur >> 5) & 63u) * k) / 196u, b = ((fur & 31u) * k) / 196u;
    if (r > 31u) r = 31u;
    if (gg > 63u) gg = 63u;
    if (b > 31u) b = 31u;
    return (uint16_t)(r << 11 | gg << 5 | b);
}

/* draws sprite id's frame with its pivot at (x, y), scaled by sx, sy (Q8: 256 = 1), mirrored, its grey pixels in tint's
 * colour (ART_NONE: as drawn). 0: the pack hasn't it */
static int art_draw(uint32_t id, uint32_t frame, int32_t x, int32_t y, uint32_t sx, uint32_t sy_q8, int32_t tint, int mirror)
{
    const thm_sprite_t *s = art_find(id);
    static uint16_t pal[256];
    static uint8_t idx[256];
    const uint16_t *ps;
    const uint8_t *mask;
    const uint32_t *rows;
    int32_t dw, dh, left, top, y0, y1, yy;
    uint32_t i;
    if (!s) return 0;
    if (!sx) sx = 256u;
    if (!sy_q8) sy_q8 = 256u;
    dw = (int32_t)((s->w * sx + 128u) >> 8);
    dh = (int32_t)((s->h * sy_q8 + 128u) >> 8);
    if (dw < 1 || dh < 1) return 1;
    left = x - (int32_t)(((uint32_t)(mirror ? s->w - 1 - s->px : s->px) * sx) >> 8);
    top = y - (int32_t)(((uint32_t)s->py * sy_q8) >> 8);
    y0 = top > sy ? top : sy;
    y1 = top + dh < sy + STRIP_H ? top + dh : sy + STRIP_H;
    if (y0 >= y1) return 1;                             /* (not in this strip) */
    ps = (const uint16_t *)(const void *)(art_base + s->pal);
    mask = art_base + s->mask;
    for (i = 0; i < s->npal && i < 256u; i++)
        pal[i] = (tint >= 0 && (s->flags & ART_TINT) && (mask[i >> 3] >> (i & 7u) & 1u)) ? art_tint(ps[i], (uint16_t)tint) : ps[i];
    rows = (const uint32_t *)(const void *)(art_base + s->rows) + (frame % s->frames) * s->h;
    for (yy = y0; yy < y1; yy++) {
        uint32_t sr = (uint32_t)((yy - top) * s->h / dh), n = 0;
        const uint8_t *r = art_base + rows[sr], *end = art_base + art_len;
        int32_t dx;
        while (n < s->w && r < end) {                   /* the row: runs and literals (never past the blob's end) */
            uint32_t c = *r++, k;
            if (c & 0x80u) { uint8_t v = r < end ? *r++ : 0u; for (k = 0; k <= (c & 0x7Fu) && n < s->w; k++) idx[n++] = v; }
            else for (k = 0; k <= c && n < s->w && r < end; k++) idx[n++] = *r++;
        }
        while (n < s->w) idx[n++] = 0;
        for (dx = 0; dx < dw; dx++) {
            uint32_t sc = (uint32_t)(dx * s->w / dw), v = idx[mirror ? s->w - 1u - sc : sc];
            if (v && v < s->npal) cv_pset(left + dx, yy - sy, pal[v]);
        }
    }
    return 1;
}

static uint32_t art_chain(const uint32_t *ids, uint32_t n, uint32_t frame, int32_t x, int32_t y, uint32_t sx,
                          uint32_t sy_q8, int32_t tint, int mirror)
{
    uint32_t i;
    for (i = 0; i < n; i++)
        if (ids[i] && art_draw(ids[i], frame, x, y, sx, sy_q8, tint, mirror)) return ids[i];
    return 0;
}

static uint32_t art_pick(const uint32_t *ids, uint32_t n)
{
    uint32_t i;
    for (i = 0; i < n; i++)
        if (ids[i] && art_has(ids[i])) return ids[i];
    return 0;
}

/* where marker dot `which` of sprite id's frame lands, the sprite drawn with its pivot at (x, y) scaled sx, sy (Q8) */
static int art_point(uint32_t id, uint32_t frame, uint32_t which, int32_t x, int32_t y, uint32_t sx, uint32_t sy_q8,
                     int mirror, int32_t *ox, int32_t *oy)
{
    const thm_sprite_t *s = id ? art_find(id) : 0;
    const int16_t *pt;
    int32_t dx;
    if (!s || !s->pts || which >= ART_NPTS) return 0;
    pt = (const int16_t *)(const void *)(art_base + s->pts) + ((frame % s->frames) * ART_NPTS + which) * 2u;
    if (pt[0] == ART_NOPT) return 0;
    if (!sx) sx = 256u;
    if (!sy_q8) sy_q8 = 256u;
    dx = mirror ? s->px - pt[0] : pt[0] - s->px;
    *ox = x + (dx * (int32_t)sx) / 256;
    *oy = y + ((pt[1] - s->py) * (int32_t)sy_q8) / 256;
    return 1;
}

static uint32_t art_frames(uint32_t id)
{
    const thm_sprite_t *s = art_find(id);
    return s ? s->frames : 0u;
}
