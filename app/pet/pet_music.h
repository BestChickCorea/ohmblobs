/*
 * pet_music.h - Scales, modes and key-LED hint masks.
 * Shared by the sequencer (quantizer), care mini-games (Modal Cooking,
 * Contour Bounce) and Guided Mode LED hints.
 */
#ifndef PET_MUSIC_H
#define PET_MUSIC_H

#include <stdint.h>

typedef enum {
    PET_MODE_IONIAN = 0,
    PET_MODE_DORIAN,      /* Savory */
    PET_MODE_PHRYGIAN,    /* Spicy  */
    PET_MODE_LYDIAN,      /* Sweet  */
    PET_MODE_MIXOLYDIAN,
    PET_MODE_AEOLIAN,
    PET_MODE_LOCRIAN,     /* Sour   */
    PET_MODE_MAJOR_PENT,
    PET_MODE_MINOR_PENT,
    PET_MODE_BLUES,       /* minor pentatonic + flat 5 */
    PET_MODE_WHOLE_TONE,
    PET_MODE_COUNT,
    PET_MODE_DAY = 0xFF   /* sentinel: use the Key & Mode of the Day */
} PetMode;

typedef struct {
    uint8_t count;        /* notes per octave, 5..8 */
    uint8_t semis[8];     /* semitone offsets from root */
} PetScale;

extern const PetScale pet_scales[PET_MODE_COUNT];

/* Scale degree (may be negative or span octaves) -> MIDI note, clamped
 * to 0..127. Uses the scale passed in so ISR callers can keep a RAM copy. */
uint8_t  pet_music_degree_to_note(const PetScale *sc, uint8_t root_midi,
                                  int16_t degree);

/* 12-bit pitch-class mask (bit n = pitch class n is in the mode). */
uint16_t pet_music_pc_mask(uint8_t root_pc, PetMode mode);

/* 27-bit mask over the FM-1 key bed (bit 0 = F3 ... bit 26 = G5).
 * Guided Mode lights these; Musician Mode skips the call. */
uint32_t pet_music_key_led_mask(uint8_t root_pc, PetMode mode);

/* 1 if MIDI note is in root/mode. */
int      pet_music_note_in_mode(uint8_t note, uint8_t root_pc, PetMode mode);

#endif /* PET_MUSIC_H */
