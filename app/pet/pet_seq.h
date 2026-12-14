/*
 * pet_seq.h - Genre-morphing Turing Machine + Euclidean rhythm sequencer.
 *
 * Threading contract (single core, see pet_config.h):
 *   MAIN LOOP  : pet_seq_init, pet_seq_apply, pet_seq_user_activity,
 *                pet_seq_inspire_now, pet_seq_get_status
 *   AUDIO ISR  : pet_seq_process   (once per 128-frame block)
 *
 * Main -> ISR control goes through a seqlock: the ISR never blocks; if it
 * catches a half-written control block it keeps the old one for one more
 * block (2.9 ms). ISR -> main status uses single-writer volatile words.
 *
 * No heap, no floats, no 64-bit math, no division in pet_seq_process.
 * The ISR path reads only RAM (no flash tables), so it is safe to move to
 * .ram_text with PET_RAM_FUNC.
 *
 * Timing: 24 PPQN pulse clock locked to the audio sample count.
 *   32nd = 3, 16th = 6, triplet 8th = 8, 8th = 12, quarter = 24 pulses.
 */
#ifndef PET_SEQ_H
#define PET_SEQ_H

#include <stdint.h>
#include "pet_types.h"
#include "pet_music.h"

#define PET_SEQ_PPQN          24
#define PET_SEQ_MAX_OFFS      16    /* pending note-offs                 */
#define PET_SEQ_DRUM_LANES    4
#define PET_SEQ_POLY_LANES    3     /* Ambient tape loops               */

/* ---------------------------------------------------------------------- */
/* Events (sequencer -> voice engine)                                     */
/* ---------------------------------------------------------------------- */
typedef enum {
    PET_EV_NOTE_ON = 0,
    PET_EV_NOTE_OFF,
    PET_EV_DRUM,        /* one-shot; note = GM drum number                 */
    PET_EV_PARAM        /* param = PetSeqParam, value                      */
} PetSeqEventType;

typedef enum {
    PET_LANE_MELODY = 0,  /* the creature's voice (mouth follows this)   */
    PET_LANE_HARMONY,     /* chords, dyads, visitor harmony              */
    PET_LANE_BASS,        /* sub-octave, DJ octave bass                  */
    PET_LANE_DRUM
} PetSeqLane;

typedef enum {
    PET_PARAM_DRIVE = 0,  /* 0..3 metal stage -> overdrive amount        */
    PET_PARAM_SUB_OCT,    /* 0/1                                         */
    PET_PARAM_DUCK,       /* sidechain pump trigger, value = depth 0..127*/
    PET_PARAM_FORMANT,    /* 0..1023 vowel position                      */
    PET_PARAM_DUTY,       /* 0 = 12.5 %, 1 = 25 %, 2 = 50 %              */
    PET_PARAM_TREMOLO,    /* amplitude tremolo depth 0..127              */
    PET_PARAM_WIND,       /* cold wind noise level 0..127                */
    PET_PARAM_INSPIRE     /* 1 = phrase start, 0 = phrase end (UI/LEDs)  */
} PetSeqParam;

typedef struct {
    uint16_t frame;       /* sample offset inside the current block      */
    uint8_t  type;        /* PetSeqEventType                             */
    uint8_t  lane;        /* PetSeqLane                                  */
    uint8_t  note;
    uint8_t  vel;
    uint8_t  param;
    uint8_t  len;         /* hint: gate length in pulses (ons only)      */
    int16_t  value;
} PetSeqEvent;

typedef void (*PetSeqEmitFn)(void *ctx, const PetSeqEvent *ev);

/* GM-style drum note numbers used by Thump */
#define PET_DRUM_KICK   36
#define PET_DRUM_RIM    37
#define PET_DRUM_SNARE  38
#define PET_DRUM_HAT    42
#define PET_DRUM_OHAT   46
#define PET_DRUM_RIDE   51
#define PET_DRUM_NOISE  39   /* chiptune noise snare / clap */

/* ---------------------------------------------------------------------- */
/* Control (main loop -> ISR)                                             */
/* ---------------------------------------------------------------------- */
typedef enum {
    PET_RUN_IDLE = 0,     /* silent until a Strike of Inspiration         */
    PET_RUN_CONTINUOUS    /* duets, hangouts, frenzy: always singing      */
} PetRunMode;

typedef struct {
    uint16_t bpm;             /* quarter-note tempo, 40..240              */
    uint8_t  day_root_pc;     /* Key of the Day 0..11                     */
    uint8_t  day_mode;        /* PetMode of the Day                       */
    uint8_t  genre;           /* AdultGenrePersona                        */
    uint8_t  sickness;        /* 0..100 sickness_metal_level              */
    uint8_t  chaos;           /* 0..255 Turing flip probability           */
    uint8_t  turing_len;      /* 2..16 loop length                        */
    uint8_t  run_mode;        /* PetRunMode                               */
    uint8_t  resident;        /* SynthEngineType of the resident pet      */
    uint8_t  thump_present;   /* drums on (resident or visiting Thump)    */
    uint8_t  frenzy;          /* Thump excitement -> Euclidean patterns   */
    uint8_t  folk_six_eight;  /* Junkyard Folk: 0 = 3/4, 1 = 6/8          */
    uint8_t  growth;          /* 0 baby, 1 teen, 2 adult: how long its songs' forms are */
    uint16_t idle_min_s;      /* inspiration gap range, seconds (<=3600)  */
    uint16_t idle_max_s;
} PetSeqControl;

void pet_seq_control_defaults(PetSeqControl *c);

/* ---------------------------------------------------------------------- */
/* Internal profile (genre + metal overlay, resolved by pet_seq_apply)    */
/* ---------------------------------------------------------------------- */
enum {
    PSF_DIATONIC    = 1u << 0,
    PSF_CHORDS      = 1u << 1,  /* stacked chord on each beat           */
    PSF_WT_RUNS     = 1u << 2,  /* Jazz whole-tone runs                 */
    PSF_M2_CLUSTER  = 1u << 3,  /* Jazz minor-2nd clusters              */
    PSF_CHUG        = 1u << 4,  /* Thrash palm-muted 16th chugs         */
    PSF_TREMOLO     = 1u << 5,  /* Overlord 32nd tremolo picking        */
    PSF_OCT_BASS    = 1u << 6,  /* DJ octave bassline                   */
    PSF_SIDECHAIN   = 1u << 7,  /* DJ duck on every beat                */
    PSF_FIFTHS      = 1u << 8,  /* Folk harmonica fifths                */
    PSF_POLY_LOOPS  = 1u << 9,  /* Ambient coprime tape loops           */
    PSF_ARP16       = 1u << 10, /* Chiptune 16th arps                   */
    PSF_DUTY_SWEEP  = 1u << 11, /* Chiptune pulse-width                 */
    PSF_TREM_BELL   = 1u << 12, /* Velvet 12/8 tremolo bell arps        */
    PSF_SWELLS      = 1u << 13, /* sustained chord pad per progression  */
    PSF_FORMANT     = 1u << 14, /* DJ / Spline vowel sweeps             */
    PSF_SUB_OCT     = 1u << 15,
    PSF_WIND        = 1u << 16
};

/* Song form: a song is a row of sections. Each letter (A..D) is a motif: a
 * Turing register seeded when the letter first appears and brought back when
 * it returns, so an A sounds like the A before it.                        */
enum {
    SEC_DRUMS_ONLY = 1u << 0,   /* intro: the groove alone                */
    SEC_NO_DRUMS   = 1u << 1,   /* breakdown                              */
    SEC_SPARSE     = 1u << 2,   /* half the notes: a build, a verse       */
    SEC_DENSE      = 1u << 3,   /* more notes: a drop, a chorus           */
    SEC_WILD       = 1u << 4,   /* a solo: the motif mutates freely       */
    SEC_VARY       = 1u << 5    /* a returning motif comes back changed a little */
};
#define PET_SEQ_FORM_MAX 8
typedef struct {
    uint8_t letter;             /* 0..3                                   */
    uint8_t bars;
    int8_t  shift;              /* scale degrees: 3 = up to IV (a bridge) */
    uint8_t flags;              /* SEC_*                                  */
} PetSection;

typedef struct {
    uint32_t flags;
    PetScale scale, scale_alt;   /* RAM copies: ISR never reads flash   */
    uint8_t  root_midi;          /* melody root note                    */
    uint8_t  root_pc;
    uint8_t  mode, mode_alt;     /* for status / LED hints              */
    uint8_t  alt_every;          /* use scale_alt on every Nth bar      */
    uint8_t  span;               /* scale degrees covered by Turing     */
    uint8_t  density;            /* 0..255 melody gate                  */
    uint8_t  step;               /* melody step, pulses                 */
    uint8_t  swing;              /* delay of odd steps, pulses          */
    uint8_t  beat;               /* pulses per beat (24, or 36 dotted)  */
    uint8_t  beats;              /* beats per bar                       */
    uint8_t  note_len;           /* pulses                              */
    uint8_t  chord_tones;        /* 0, 3 triad, 4 seventh, 5 ninth      */
    int8_t   prog[4];            /* chord roots (scale degrees)         */
    uint8_t  prog_bars;          /* bars per chord                      */
    uint8_t  chaos_floor;
    uint8_t  drive;              /* MetalStage                          */
    uint8_t  drum_step;          /* pulses                              */
    uint8_t  drum_swing;
    uint8_t  drum_steps;         /* steps per bar (<= 32)               */
    uint32_t drum_mask[PET_SEQ_DRUM_LANES];
    uint8_t  drum_note[PET_SEQ_DRUM_LANES];
    uint8_t  drum_vel[PET_SEQ_DRUM_LANES];
    PetSection form[PET_SEQ_FORM_MAX];   /* this genre's song form           */
    uint8_t  form_len;
    uint8_t  form_solo;          /* continuous: every other time round is a solo */
} PetSeqProfile;

typedef struct {
    PetSeqControl ctl;
    PetSeqProfile prof;
    uint32_t      spp_q8;        /* samples per pulse, Q8               */
    uint32_t      idle_min_frames, idle_span_q;   /* span >> 8          */
} PetSeqShadow;

/* ---------------------------------------------------------------------- */
/* Sequencer state                                                        */
/* ---------------------------------------------------------------------- */
typedef struct {
    uint8_t  note, lane;
    uint16_t left;               /* pulses until note-off               */
} PetSeqOff;

typedef struct {
    /* control plane (seqlock) */
    PetSeqShadow      pending;
    volatile uint32_t pending_ver;
    uint32_t          applied_ver;

    /* live copy used by the ISR */
    PetSeqShadow      live;

    /* clock */
    uint32_t countdown_q8;
    uint16_t pulse_in_bar, ppb;
    uint8_t  mel_phase, mel_step;
    uint8_t  drum_phase, drum_idx;
    uint8_t  beat_phase, beat_idx;
    uint8_t  prog_idx, prog_count;
    uint8_t  alt_count, use_alt;
    uint32_t bar;

    /* per-block emit context (ISR only) */
    PetSeqEmitFn emit_fn;
    void        *emit_ctx;
    uint16_t     cur_frame, n_events;
    uint32_t     main_rng;       /* main-loop RNG (apply-time choices)  */

    /* Turing Machine */
    uint16_t reg;
    uint32_t rng;                /* xorshift32, ISR-owned               */

    /* genre helpers */
    int16_t  last_deg;
    uint8_t  run_left, run_note; /* whole-tone run                      */
    uint8_t  arp_idx, trem_hits, arp_gate;
    int16_t  arp_base;
    uint8_t  poly_pos[PET_SEQ_POLY_LANES];
    uint8_t  params_dirty;

    /* singing / inspiration / accompaniment lock */
    uint8_t  singing;            /* phrase active                       */
    uint8_t  inspire_req;        /* start at next bar                   */
    uint8_t  phrase_bars_left;
    uint8_t  quiet_bars;         /* bars since last user note           */
    /* song form */
    uint16_t seeds[4];           /* each letter's motif                 */
    uint8_t  seen;               /* letters heard so far this song      */
    uint8_t  sec, sec_left, sec_flags, loops, cadence;
    int8_t   shift;              /* this section's harmony, scale degrees */
    /* ear fatigue: a phrase plays at most 4 times in a row, then a bar breaks it up */
    uint16_t bar_regs[4];        /* the register at the last 4 bar starts */
    uint8_t  loop_bars;          /* bars that repeated an earlier one     */
    uint8_t  breaking;           /* this bar is a break-up (a fill)       */
    uint8_t  sec_new;            /* a section began at this bar           */
    uint16_t break_save;         /* the phrase to come back to after it   */
    volatile uint32_t st_breaks; /* break-ups so far (tests)              */
    uint32_t idle_frames, idle_target;

    PetSeqOff offs[PET_SEQ_MAX_OFFS];

    /* main -> ISR, single writer each */
    volatile uint32_t user_activity;   /* main increments               */
    volatile uint32_t inspire_force;   /* main increments               */
    volatile uint32_t hush;            /* main increments               */
    uint32_t          user_seen, force_seen, hush_seen;

    /* ISR -> main status, single writer each */
    volatile uint32_t st_inspirations; /* phrases started (lightbulb)   */
    volatile uint8_t  st_singing;
    volatile uint8_t  st_locked;
    volatile int8_t   st_degree;       /* last melody degree (visitors) */
    volatile uint8_t  st_root_pc, st_mode, st_home_mode;   /* st_mode: this bar's; st_home_mode: the song's own */
    volatile uint16_t st_bar_lo;
    volatile uint8_t  st_section;      /* letter of the section singing (A=0), for tests */
    volatile int8_t   st_chord;        /* the chord now: its scale degree in the song's mode (with the section's shift) */
    volatile uint8_t  st_chord_n;      /* counts chord changes (a new chord: a new number) */
    /* Bandleader: you hold the chords, it solos over them (set from the main loop) */
    volatile uint16_t band_pcs;        /* the pitch classes you hold (0: not leading) */
    volatile uint8_t  band_energy;     /* 0 long pads: spacious; 1; 2 rhythmic stabs: runs */
    volatile uint8_t  mel_mute;        /* its tune rests (an answer is singing over the backing) */
    volatile uint8_t  st_beat;
} PetSeq;

typedef struct {
    uint32_t inspirations;
    uint8_t  singing, locked;
    int8_t   degree;
    uint8_t  root_pc, mode;      /* effective, for Guided Mode LEDs     */
    uint16_t bar;
    uint8_t  beat;
} PetSeqStatus;

/* ---------------------------------------------------------------------- */
/* API                                                                    */
/* ---------------------------------------------------------------------- */
void     pet_seq_init(PetSeq *s, uint32_t seed);
void     pet_seq_apply(PetSeq *s, const PetSeqControl *c);     /* main  */
void     pet_seq_user_activity(PetSeq *s);   /* any key-bed note-on     */
void     pet_seq_inspire_now(PetSeq *s);     /* debug / care triggers   */
void     pet_seq_hush(PetSeq *s);            /* end a song now (idle)   */
void     pet_seq_get_status(const PetSeq *s, PetSeqStatus *out);
/* Bandleader: you hold a chord (its pitch classes, 0 to stop) and it solos over it. Main loop. */
void     pet_seq_band(PetSeq *s, uint16_t pcs, uint8_t energy);
void     pet_seq_mute_melody(PetSeq *s, int mute);
uint16_t pet_seq_process(PetSeq *s, uint16_t nframes,
                         PetSeqEmitFn emit, void *ctx);         /* ISR   */

/* Diatonic harmony for visiting melodic pets: resident's current degree
 * + interval (2 = a 3rd, 4 = a 5th) in the effective scale. Main loop. */
uint8_t  pet_seq_harmony_note(const PetSeq *s, int8_t interval_degrees,
                              int8_t octave);

/* Euclidean rhythm E(k,n) rotated by rot, bit i = step i. n <= 32.
 * Also used by Rhythm Hurdles to light key LEDs. */
uint32_t pet_euclid(uint8_t k, uint8_t n, uint8_t rot);

#endif /* PET_SEQ_H */
