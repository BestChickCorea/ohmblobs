/*
 * pet_types.h - Shared enums for Synthagotchi (M-VAVE FM-1 virtual pet).
 * Pure C99, no platform dependencies. Safe to include from ISR code.
 */
#ifndef PET_TYPES_H
#define PET_TYPES_H

#include <stdint.h>

/* Stored as uint8_t in save records: C enums are int-sized (4 bytes) and
 * would blow the 64-byte save budget, so these are plain value lists. */
typedef enum {
    ENGINE_ALGOR_FM = 0,
    ENGINE_BELLOWS_VA,
    ENGINE_SPLINE_WT,
    ENGINE_THUMP_DRUM,
    ENGINE_COUNT
} SynthEngineType;

typedef enum {
    STAGE_EGG = 0,
    STAGE_BABY,
    STAGE_TEEN,
    STAGE_ADULT
} LifeStage;

typedef enum {
    GENRE_NONE = 0,          /* Default / Baby: cheerful diatonic      */
    GENRE_JAZZ_CAT,
    GENRE_BLACK_METAL,
    GENRE_CLUB_DJ,
    GENRE_JUNKYARD_FOLK,
    GENRE_AMBIENT_SPACE,
    GENRE_CHIPTUNE,
    GENRE_VELVET_CROONER,
    GENRE_COUNT
} AdultGenrePersona;

/* Progressive "Sickness" (metal) stages, derived from sickness_metal_level. */
typedef enum {
    METAL_COZY = 0,
    METAL_GRUNGE,            /* Stage 1 */
    METAL_THRASH,            /* Stage 2 */
    METAL_OVERLORD           /* Stage 3 */
} MetalStage;

static inline MetalStage pet_metal_stage(uint8_t level)
{
    if (level < 25u) return METAL_COZY;
    if (level < 50u) return METAL_GRUNGE;
    if (level < 75u) return METAL_THRASH;
    return METAL_OVERLORD;
}

#endif /* PET_TYPES_H */
