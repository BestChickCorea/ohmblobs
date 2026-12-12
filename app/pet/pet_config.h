/*
 * pet_config.h - Build-wide budgets and portability macros.
 *
 * Every number here comes from the fm1-dev wiki (Dec 2026) unless marked
 * ASSUMPTION. Override any of them from the build system with -D.
 */
#ifndef PET_CONFIG_H
#define PET_CONFIG_H

/* ---- Audio (ALNK0 path) ---------------------------------------------- */
#ifndef PET_SAMPLE_RATE
#define PET_SAMPLE_RATE        44118u   /* 24 MHz / 544 ~= 44117.647 Hz   */
#endif
#ifndef PET_AUDIO_BLOCK
#define PET_AUDIO_BLOCK        128u     /* frames per DMA half (~2.9 ms)  */
#endif

/* ---- Display: ST7789-class, SPI1, RGB565 big-endian, no TE line ------ */
#define PET_LCD_W              240
#define PET_LCD_H              240
#ifndef PET_GFX_STRIP_H
#define PET_GFX_STRIP_H        40       /* 6 strips; 160/40 = 4 -> the
                                           wall/floor seam is a strip edge */
#endif

/* ---- Input: 27 keys F3..G5, 14 buttons, 7 detented encoders ---------- */
#define PET_KEY_COUNT          27
#define PET_KEY_LOWEST_NOTE    53       /* F3 */
#define PET_BUTTON_COUNT       14
#define PET_ENCODER_COUNT      7

/* ---- Portability ----------------------------------------------------- */
/* Compiler barrier for the single-core seqlock between main loop and ISR.
 * ASSUMPTION: pet audio + UI both run on core 0. If the sequencer is ever
 * moved to core 1, replace with a real hardware memory barrier. */
#if defined(__GNUC__) || defined(__clang__)
#define PET_BARRIER()          __asm__ __volatile__("" ::: "memory")
#else
#define PET_BARRIER()          do { } while (0)
#endif

/* Place hot ISR code/data in RAM on target to avoid I-cache misses and
 * XIP stalls. Host builds leave these empty. */
#ifndef PET_RAM_FUNC
#define PET_RAM_FUNC
#endif

#define PET_STATIC_ASSERT(cond, name) \
    typedef char pet_static_assert_##name[(cond) ? 1 : -1]

#endif /* PET_CONFIG_H */
