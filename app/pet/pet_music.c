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
