#include "pet_music.h"
#include "pet_config.h"

const PetScale pet_scales[PET_MODE_COUNT] = {
    [PET_MODE_IONIAN]     = { 7, { 0, 2, 4, 5, 7, 9, 11 } },
    [PET_MODE_DORIAN]     = { 7, { 0, 2, 3, 5, 7, 9, 10 } },
    [PET_MODE_PHRYGIAN]   = { 7, { 0, 1, 3, 5, 7, 8, 10 } },
    [PET_MODE_LYDIAN]     = { 7, { 0, 2, 4, 6, 7, 9, 11 } },
    [PET_MODE_MIXOLYDIAN] = { 7, { 0, 2, 4, 5, 7, 9, 10 } },
    [PET_MODE_AEOLIAN]    = { 7, { 0, 2, 3, 5, 7, 8, 10 } },
    [PET_MODE_LOCRIAN]    = { 7, { 0, 1, 3, 5, 6, 8, 10 } },
    [PET_MODE_MAJOR_PENT] = { 5, { 0, 2, 4, 7, 9 } },
    [PET_MODE_MINOR_PENT] = { 5, { 0, 3, 5, 7, 10 } },
    [PET_MODE_BLUES]      = { 6, { 0, 3, 5, 6, 7, 10 } },
    [PET_MODE_WHOLE_TONE] = { 6, { 0, 2, 4, 6, 8, 10 } },
};

PET_RAM_FUNC
uint8_t pet_music_degree_to_note(const PetScale *sc, uint8_t root_midi,
                                 int16_t degree)
{
    int16_t oct = 0;
    int16_t n   = (int16_t)sc->count;
    int16_t note;

    if (n == 0) return root_midi;
    if (degree >  64) degree =  64;          /* bound the loops below */
    if (degree < -64) degree = -64;
    while (degree < 0)  { degree = (int16_t)(degree + n); oct--; }
    while (degree >= n) { degree = (int16_t)(degree - n); oct++; }

    note = (int16_t)(root_midi + oct * 12 + sc->semis[degree]);
    if (note < 0)   note = 0;
    if (note > 127) note = 127;
    return (uint8_t)note;
}

uint16_t pet_music_pc_mask(uint8_t root_pc, PetMode mode)
{
    const PetScale *sc;
    uint16_t mask = 0;
    uint8_t i;

    if ((unsigned)mode >= PET_MODE_COUNT) return 0;
    sc = &pet_scales[mode];
    root_pc %= 12u;
    for (i = 0; i < sc->count; i++) {
        uint8_t pc = (uint8_t)((root_pc + sc->semis[i]) % 12u);
        mask |= (uint16_t)(1u << pc);
    }
    return mask;
}

uint32_t pet_music_key_led_mask(uint8_t root_pc, PetMode mode)
{
    uint16_t pcs = pet_music_pc_mask(root_pc, mode);
    uint32_t out = 0;
    uint8_t k;

    for (k = 0; k < PET_KEY_COUNT; k++) {
        uint8_t pc = (uint8_t)((PET_KEY_LOWEST_NOTE + k) % 12u);
        if (pcs & (1u << pc)) out |= (1ul << k);
    }
    return out;
}

int pet_music_note_in_mode(uint8_t note, uint8_t root_pc, PetMode mode)
{
    return (pet_music_pc_mask(root_pc, mode) >> (note % 12u)) & 1u;
}

/* ---- chords ------------------------------------------------------------- */
uint8_t pet_degree_pc(uint8_t root_pc, PetMode mode, int16_t degree)
{
    const PetScale *sc = &pet_scales[mode < PET_MODE_COUNT ? mode : PET_MODE_IONIAN];
    int16_t n = (int16_t)sc->count, d = (int16_t)(((degree % n) + n) % n);
    return (uint8_t)((root_pc + sc->semis[d]) % 12u);
}
uint16_t pet_chord_in_mode(uint8_t root_pc, PetMode mode, int16_t degree, uint8_t notes)
{
    uint16_t m = 0;
    uint8_t i;
    for (i = 0; i < notes; i++) m = (uint16_t)(m | 1u << pet_degree_pc(root_pc, mode, (int16_t)(degree + 2 * i)));
    return m;
}
int pet_pc_degree(uint8_t root_pc, PetMode mode, uint8_t pc)
{
    const PetScale *sc = &pet_scales[mode < PET_MODE_COUNT ? mode : PET_MODE_IONIAN];
    uint8_t i;
    for (i = 0; i < sc->count; i++)
        if ((root_pc + sc->semis[i]) % 12u == pc % 12u) return i;
    return -1;
}

static const uint16_t k_chord_shape[CHORD_QUALITY_COUNT] = {   /* intervals above the root, as bits */
    [CHORD_MAJ] = 1u | 1u << 4 | 1u << 7,          [CHORD_MIN] = 1u | 1u << 3 | 1u << 7,
    [CHORD_DIM] = 1u | 1u << 3 | 1u << 6,          [CHORD_AUG] = 1u | 1u << 4 | 1u << 8,
    [CHORD_SUS2] = 1u | 1u << 2 | 1u << 7,         [CHORD_SUS4] = 1u | 1u << 5 | 1u << 7,
    [CHORD_FIVE] = 1u | 1u << 7,
    [CHORD_MAJ7] = 1u | 1u << 4 | 1u << 7 | 1u << 11, [CHORD_DOM7] = 1u | 1u << 4 | 1u << 7 | 1u << 10,
    [CHORD_MIN7] = 1u | 1u << 3 | 1u << 7 | 1u << 10, [CHORD_HALFDIM7] = 1u | 1u << 3 | 1u << 6 | 1u << 10,
    [CHORD_DIM7] = 1u | 1u << 3 | 1u << 6 | 1u << 9,  [CHORD_MINMAJ7] = 1u | 1u << 3 | 1u << 7 | 1u << 11,
    [CHORD_7SUS4] = 1u | 1u << 5 | 1u << 7 | 1u << 10,
    [CHORD_ADD9] = 1u | 1u << 2 | 1u << 4 | 1u << 7,
    [CHORD_DOM9] = 1u | 1u << 2 | 1u << 4 | 1u << 7 | 1u << 10,
    [CHORD_MAJ9] = 1u | 1u << 2 | 1u << 4 | 1u << 7 | 1u << 11,
    [CHORD_MIN9] = 1u | 1u << 2 | 1u << 3 | 1u << 7 | 1u << 10,
};
static const char *const k_chord_suffix[CHORD_QUALITY_COUNT] = {
    "", "m", "dim", "aug", "sus2", "sus4", "5", "maj7", "7", "m7", "m7b5", "dim7", "m(maj7)", "7sus4",
    "add9", "9", "maj9", "m9" };
/* Seventh chords played without their fifth still count (a "shell": root, 3rd, 7th) */
static const uint16_t k_shell[CHORD_QUALITY_COUNT] = {
    [CHORD_MAJ7] = 1u | 1u << 4 | 1u << 11, [CHORD_DOM7] = 1u | 1u << 4 | 1u << 10, [CHORD_MIN7] = 1u | 1u << 3 | 1u << 10 };

static uint16_t rotate_down(uint16_t m, uint8_t by)   /* the mask, with pitch class "by" as 0 */
{
    by %= 12u;
    return (uint16_t)(((m >> by) | (m << (12u - by))) & 0xFFFu);
}
int pet_chord_name(uint16_t pc_mask, uint8_t bass_pc, uint8_t *root, uint8_t *quality)
{
    int found = 0;
    uint8_t r, q, pass;
    pc_mask &= 0xFFFu;
    if (!pc_mask) return 0;
    for (pass = 0; pass < 2 && !found; pass++) {          /* first the bass as the root, then any */
        for (r = 0; r < 12u && !found; r++) {
            uint8_t rr = pass == 0 ? (uint8_t)(bass_pc % 12u) : r;
            uint16_t rel;
            if (!(pc_mask >> rr & 1u)) { if (pass == 0) break; continue; }
            rel = rotate_down(pc_mask, rr);
            for (q = 0; q < CHORD_QUALITY_COUNT; q++)
                if (rel == k_chord_shape[q] || (k_shell[q] && rel == k_shell[q])) {
                    *root = rr; *quality = q; found = 1; break;
                }
            if (pass == 0) break;
        }
    }
    return found;
}
const char *pet_chord_suffix(uint8_t quality) { return quality < CHORD_QUALITY_COUNT ? k_chord_suffix[quality] : "?"; }
int pet_chord_is_minorish(uint8_t q)
{
    return q == CHORD_MIN || q == CHORD_DIM || q == CHORD_MIN7 || q == CHORD_HALFDIM7 || q == CHORD_DIM7 ||
           q == CHORD_MINMAJ7 || q == CHORD_MIN9;
}
