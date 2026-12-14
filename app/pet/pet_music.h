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

/* ---- chords -------------------------------------------------------------
 * A chord in a mode: stack every other note of the mode's scale on a degree
 * (3 notes: a triad; 4: its seventh chord). As a 12-bit pitch-class mask.  */
uint16_t pet_chord_in_mode(uint8_t root_pc, PetMode mode, int16_t degree, uint8_t notes);
/* The pitch class of a degree of the mode (degree 0 = the root). */
uint8_t  pet_degree_pc(uint8_t root_pc, PetMode mode, int16_t degree);
/* The degree (0..6) of a pitch class in the mode, or -1 if it isn't in it. */
int      pet_pc_degree(uint8_t root_pc, PetMode mode, uint8_t pc);

typedef enum {
    CHORD_MAJ, CHORD_MIN, CHORD_DIM, CHORD_AUG, CHORD_SUS2, CHORD_SUS4, CHORD_FIVE,
    CHORD_MAJ7, CHORD_DOM7, CHORD_MIN7, CHORD_HALFDIM7, CHORD_DIM7, CHORD_MINMAJ7, CHORD_7SUS4,
    CHORD_ADD9, CHORD_DOM9, CHORD_MAJ9, CHORD_MIN9,
    CHORD_QUALITY_COUNT
} PetChordQuality;
/* What chord are these pitch classes? The bass note's pitch class wins a tie
 * (so a C in the bass over E-G is C, not an inversion's other name).
 * Returns 1 and fills root and quality, or 0 if it isn't a chord it knows. */
int pet_chord_name(uint16_t pc_mask, uint8_t bass_pc, uint8_t *root, uint8_t *quality);
const char *pet_chord_suffix(uint8_t quality);   /* "", "m", "dim", "maj7", ... */
int pet_chord_is_minorish(uint8_t quality);      /* minor, dim, m7, m7b5, dim7, m(maj7), m9: a lowercase numeral */

#endif /* PET_MUSIC_H */
