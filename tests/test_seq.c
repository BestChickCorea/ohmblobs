/* Host tests for pet_seq / pet_music / pet_gfx layout. Build: make test */
#include <stdio.h>
#include <string.h>
#include "pet_seq.h"
#include "pet_gfx.h"
#include "pet_config.h"

static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("  FAIL %s:%d: ", __FILE__, __LINE__); \
                           printf(__VA_ARGS__); printf("\n"); } } while (0)

/* ---- event sink that validates note on/off pairing ---------------------- */
typedef struct {
    uint8_t  active[4][128];
    uint32_t ons, offs, drums, params, orphan_offs, bad_frame;
    uint32_t mel_ons, mel_out_of_scale;
    uint16_t scale_mask; int check_scale;
    uint16_t nframes;
    uint32_t inspire_on, inspire_off, ducks, duty;
    int      verbose;
} Sink;

static const char *lane_name[] = { "MEL", "HAR", "BAS", "DRM" };

static void sink(void *ctx, const PetSeqEvent *e)
{
    Sink *k = (Sink *)ctx;
    if (e->frame >= k->nframes) k->bad_frame++;
    switch (e->type) {
    case PET_EV_NOTE_ON:
        k->ons++;
        k->active[e->lane][e->note]++;
        if (e->lane == PET_LANE_MELODY) {
            k->mel_ons++;
            if (k->check_scale && !((k->scale_mask >> (e->note % 12)) & 1)) k->mel_out_of_scale++;
        }
        if (k->verbose) printf("    +%-3s n%-3u v%-3u len%u\n", lane_name[e->lane], e->note, e->vel, e->len);
        break;
    case PET_EV_NOTE_OFF:
        k->offs++;
        if (k->active[e->lane][e->note]) k->active[e->lane][e->note]--; else k->orphan_offs++;
        break;
    case PET_EV_DRUM:
        k->drums++;
        if (k->verbose) printf("    *DRM %u v%u\n", e->note, e->vel);
        break;
    default:
        k->params++;
        if (e->param == PET_PARAM_INSPIRE) { if (e->value) k->inspire_on++; else k->inspire_off++; }
        if (e->param == PET_PARAM_DUCK) k->ducks++;
        if (e->param == PET_PARAM_DUTY) k->duty++;
        break;
    }
}

static uint32_t hanging(const Sink *k)
{
    uint32_t n = 0; int l, i;
    for (l = 0; l < 4; l++) for (i = 0; i < 128; i++) n += k->active[l][i];
    return n;
}

static void run_frames(PetSeq *s, Sink *k, uint32_t frames)
{
    k->nframes = PET_AUDIO_BLOCK;
    while (frames >= PET_AUDIO_BLOCK) { pet_seq_process(s, PET_AUDIO_BLOCK, sink, k); frames -= PET_AUDIO_BLOCK; }
}

static const char *genre_name[GENRE_COUNT] = {
    "Default/Baby", "Jazz Cat", "Black Metal", "Club DJ", "Junkyard Folk",
    "Ambient Space", "Chiptune", "Velvet Crooner" };

/* ------------------------------------------------------------------------ */
static void test_euclid(void)
{
    uint32_t m; int i, c;
    printf("[euclid]\n");
    CHECK(pet_euclid(3, 8, 0) == 0x49, "E(3,8) = %#x", pet_euclid(3, 8, 0));     /* x..x..x. */
    CHECK(pet_euclid(0, 8, 0) == 0, "E(0,8)");
    CHECK(pet_euclid(8, 8, 0) == 0xFF, "E(8,8)");
    CHECK(pet_euclid(4, 16, 0) == 0x1111, "E(4,16) = four on the floor");
    CHECK(pet_euclid(3, 8, 1) == 0x92, "E(3,8) rot1 = %#x", pet_euclid(3, 8, 1));
    for (int k = 1; k <= 16; k++) {
        m = pet_euclid((uint8_t)k, 16, 3);
        for (c = 0, i = 0; i < 32; i++) c += (int)((m >> i) & 1u);
        CHECK(c == k && (m >> 16) == 0, "E(%d,16) popcount %d", k, c);
    }
    CHECK(pet_euclid(5, 32, 0) != 0, "n=32 works");
}

static void test_music(void)
{
    printf("[music]\n");
    uint32_t leds = pet_music_key_led_mask(0, PET_MODE_IONIAN);  /* C major on F3..G5 */
    int c = 0; for (int i = 0; i < 27; i++) c += (int)((leds >> i) & 1u);
    CHECK(c == 16, "C major lights %d of 27 keys (expect 16)", c);
    CHECK(((leds >> 7) & 1u) == 1u, "C4 (key 7) lit");
    CHECK(((leds >> 1) & 1u) == 0u, "F#3 (key 1) dark");
    CHECK(pet_music_degree_to_note(&pet_scales[PET_MODE_DORIAN], 62, 2) == 65, "D dorian deg2 = F");
    CHECK(pet_music_degree_to_note(&pet_scales[PET_MODE_IONIAN], 60, -1) == 59, "deg -1 = B3");
    CHECK(pet_music_degree_to_note(&pet_scales[PET_MODE_IONIAN], 60, 7) == 72, "deg 7 = C5");
    CHECK(pet_music_degree_to_note(&pet_scales[PET_MODE_IONIAN], 120, 64) == 127, "clamp hi");
}

/* Every genre, continuous mode, Thump present: pairing, timing, scale */
static void test_genres(void)
{
    static const int scale_safe[GENRE_COUNT] = { 1, 0, 0, 1, 1, 1, 1, 1 };
    printf("[genres]  (16 bars each @ 120 bpm, continuous, Thump visiting)\n");
    for (int g = 0; g < GENRE_COUNT; g++) {
        static PetSeq s; static Sink k; PetSeqControl c; PetSeqStatus st;
        memset(&k, 0, sizeof k);
        pet_seq_init(&s, 1234u + (uint32_t)g);
        pet_seq_control_defaults(&c);
        c.genre = (uint8_t)g; c.bpm = 120; c.run_mode = PET_RUN_CONTINUOUS;
        c.thump_present = 1; c.day_root_pc = 2; c.day_mode = PET_MODE_DORIAN;
        pet_seq_apply(&s, &c);
        k.nframes = PET_AUDIO_BLOCK;
        pet_seq_process(&s, PET_AUDIO_BLOCK, sink, &k);   /* adopt */
        pet_seq_get_status(&s, &st);
        k.scale_mask = pet_music_pc_mask(st.root_pc, (PetMode)st.mode);
        k.check_scale = scale_safe[g] && s.live.prof.alt_every == 0;

        /* 16 bars: bar length in frames = ppb * spp */
        uint32_t frames = (uint32_t)(((uint64_t)s.ppb * 16u * s.live.spp_q8) >> 8);
        run_frames(&s, &k, frames);
        pet_seq_get_status(&s, &st);

        /* let everything ring out: switch to idle (phrase ends) */
        printf("  %-15s bars=%-3u ons=%-5u mel=%-4u drums=%-4u params=%-4u root=%u mode=%u ppb=%u\n",
               genre_name[g], (unsigned)s.bar, (unsigned)k.ons, (unsigned)k.mel_ons,
               (unsigned)k.drums, (unsigned)k.params, st.root_pc, st.mode, s.ppb);
        CHECK(s.bar >= 15 && s.bar <= 17, "%s: tempo -> %u bars", genre_name[g], (unsigned)s.bar);
        CHECK(k.orphan_offs == 0, "%s: %u orphan note-offs", genre_name[g], (unsigned)k.orphan_offs);
        CHECK(k.bad_frame == 0, "%s: event frame out of block", genre_name[g]);
        CHECK(hanging(&k) <= PET_SEQ_MAX_OFFS, "%s: %u hanging notes", genre_name[g], (unsigned)hanging(&k));
        CHECK(k.mel_out_of_scale == 0, "%s: %u melody notes out of scale", genre_name[g], (unsigned)k.mel_out_of_scale);
        CHECK(k.mel_ons > 0 || g == GENRE_NONE, "%s: no melody", genre_name[g]);
        CHECK(k.ons == k.offs + hanging(&k), "%s: on/off accounting", genre_name[g]);
        if (g == GENRE_CLUB_DJ)  CHECK(k.ducks >= 60, "DJ sidechain ducks %u", (unsigned)k.ducks);
        if (g == GENRE_CHIPTUNE) CHECK(k.duty > 0, "chip duty sweep");
        if (g == GENRE_VELVET_CROONER) {
            CHECK(st.root_pc == 6 && s.ppb == 144, "velvet = F# 12/8");
        }
        if (g == GENRE_JUNKYARD_FOLK) CHECK(s.ppb == 72, "folk 3/4");
    }
}

/* Accompaniment lock: chaos 255, but player keeps playing -> register
 * must loop exactly with period turing_len (8 steps = 1 bar of 8ths). */
static void test_lock(void)
{
    static PetSeq s; static Sink k; PetSeqControl c; PetSeqStatus st;
    uint16_t regs[12]; int n = 0; uint32_t last_bar = 0;
    printf("[accompaniment lock]\n");
    memset(&k, 0, sizeof k);
    pet_seq_init(&s, 77);
    pet_seq_control_defaults(&c);
    c.run_mode = PET_RUN_CONTINUOUS; c.chaos = 255; c.turing_len = 8; c.bpm = 120;
    pet_seq_apply(&s, &c);
    k.nframes = PET_AUDIO_BLOCK;
    for (int b = 0; b < 20000 && n < 12; b++) {
        pet_seq_user_activity(&s);
        uint16_t was = s.reg;               /* the register as the bar ended */
        pet_seq_process(&s, PET_AUDIO_BLOCK, sink, &k);
        if (s.bar != last_bar) { last_bar = s.bar; if (s.bar > 2) regs[n++] = was; }
    }
    pet_seq_get_status(&s, &st);
    CHECK(st.locked == 1, "locked while playing");
    /* it loops while you play, but no more than 4 times running: then a bar breaks it up and it comes back */
    int run = 1, longest = 1, back = 0;
    for (int i = 1; i < n; i++) {
        if (regs[i] == regs[i - 1]) { if (++run > longest) longest = run; } else run = 1;
        if (i >= 2 && regs[i] == regs[0] && regs[i - 1] != regs[0]) back = 1;
    }
    CHECK(n == 12 && longest == 4, "a locked loop plays 4 times, no more (longest run %d of %d)", longest, n);
    CHECK(back, "after the break-up the loop comes back");
    CHECK(s.st_breaks >= 1, "a break-up happened");
    if (longest != 4) { for (int i = 0; i < n; i++) printf(" %04x", regs[i]); printf("  breaks=%u\n", (unsigned)s.st_breaks); }

    /* stop playing: lock releases after 2 quiet bars and mutation resumes */
    uint32_t start_bar = s.bar;
    while (s.bar < start_bar + 4) pet_seq_process(&s, PET_AUDIO_BLOCK, sink, &k);
    pet_seq_get_status(&s, &st);
    CHECK(st.locked == 0, "lock released after quiet bars");
    uint16_t r0 = s.reg; int changed = 0; uint32_t b0 = s.bar;
    while (s.bar < b0 + 3) { pet_seq_process(&s, PET_AUDIO_BLOCK, sink, &k); if (s.bar > b0 && s.reg != r0) changed = 1; }
    CHECK(changed, "mutation resumed");
    printf("  locked reg=%#06x held for %d bars, then released\n", regs[0], n);
}

/* Strike of Inspiration in idle mode, 1-2 s gaps for the test */
static void test_inspiration(void)
{
    static PetSeq s; static Sink k; PetSeqControl c; PetSeqStatus st;
    printf("[strike of inspiration]\n");
    memset(&k, 0, sizeof k);
    pet_seq_init(&s, 4242);
    pet_seq_control_defaults(&c);
    c.bpm = 120; c.idle_min_s = 1; c.idle_max_s = 2;
    pet_seq_apply(&s, &c);
    run_frames(&s, &k, PET_SAMPLE_RATE * 60u);          /* one minute */
    pet_seq_get_status(&s, &st);
    printf("  60 s idle: %u phrases started, %u ended, %u melody notes\n",
           (unsigned)k.inspire_on, (unsigned)k.inspire_off, (unsigned)k.mel_ons);
    CHECK(st.inspirations == k.inspire_on, "status counter matches events");
    CHECK(k.inspire_on >= 2 && k.inspire_on <= 6, "phrase count %u (4-8 bars + 1-2 s gaps)", (unsigned)k.inspire_on);
    CHECK(k.inspire_off + 1 >= k.inspire_on, "phrases end");
    CHECK(k.orphan_offs == 0, "orphan offs");

    /* silence before the first phrase: nothing but params */
    memset(&k, 0, sizeof k);
    pet_seq_init(&s, 5); c.idle_min_s = 30; c.idle_max_s = 30; pet_seq_apply(&s, &c);
    run_frames(&s, &k, PET_SAMPLE_RATE * 10u);
    CHECK(k.ons == 0, "silent while waiting");
    pet_seq_inspire_now(&s);
    run_frames(&s, &k, PET_SAMPLE_RATE * 3u);
    CHECK(k.inspire_on == 1 && k.mel_ons > 0, "forced inspiration sings");
}

static void test_metal(void)
{
    static const struct { uint8_t lvl; uint8_t mode; uint8_t drive; } cases[] = {
        { 10, PET_MODE_IONIAN, 0 }, { 30, PET_MODE_BLUES, 1 },
        { 60, PET_MODE_AEOLIAN, 2 }, { 90, PET_MODE_PHRYGIAN, 3 } };
    printf("[sickness stages]\n");
    for (unsigned i = 0; i < 4; i++) {
        static PetSeq s; static Sink k; PetSeqControl c; PetSeqStatus st;
        memset(&k, 0, sizeof k);
        pet_seq_init(&s, 9);
        pet_seq_control_defaults(&c);
        c.sickness = cases[i].lvl; c.run_mode = PET_RUN_CONTINUOUS; c.thump_present = 1;
        pet_seq_apply(&s, &c);
        run_frames(&s, &k, PET_SAMPLE_RATE * 2u);
        pet_seq_get_status(&s, &st);
        printf("  sickness %3u -> drive %u mode %u flags %#07x mel %u drums %u\n", cases[i].lvl,
               s.live.prof.drive, s.live.prof.mode, (unsigned)s.live.prof.flags,
               (unsigned)k.mel_ons, (unsigned)k.drums);
        CHECK(s.live.prof.mode == cases[i].mode, "stage mode");
        CHECK(s.live.prof.drive == cases[i].drive, "stage drive");
        CHECK(k.orphan_offs == 0, "orphans");
    }
}

static void test_frenzy_and_thump(void)
{
    static PetSeq s; static Sink k; PetSeqControl c;
    printf("[thump resident + frenzy]\n");
    memset(&k, 0, sizeof k);
    pet_seq_init(&s, 31);
    pet_seq_control_defaults(&c);
    c.resident = ENGINE_THUMP_DRUM; c.thump_present = 1; c.frenzy = 1;
    c.run_mode = PET_RUN_CONTINUOUS; c.bpm = 140;
    pet_seq_apply(&s, &c);
    run_frames(&s, &k, PET_SAMPLE_RATE * 4u);
    printf("  kick %#06x snare %#06x hat %#06x  drums=%u melody=%u\n",
           (unsigned)s.live.prof.drum_mask[0], (unsigned)s.live.prof.drum_mask[1],
           (unsigned)s.live.prof.drum_mask[2], (unsigned)k.drums, (unsigned)k.mel_ons);
    CHECK(k.mel_ons == 0 && k.drums > 0, "Thump's voice is drums only");
    CHECK(s.live.prof.drum_mask[0] != 0x1111, "frenzy replaced four-on-floor");
}

static void demo_bar(int g)
{
    static PetSeq s; static Sink k; PetSeqControl c;
    memset(&k, 0, sizeof k);
    pet_seq_init(&s, 2026);
    pet_seq_control_defaults(&c);
    c.genre = (uint8_t)g; c.run_mode = PET_RUN_CONTINUOUS; c.bpm = 100;
    pet_seq_apply(&s, &c);
    printf("  -- %s, first beat --\n", genre_name[g]);
    k.verbose = 1; k.nframes = PET_AUDIO_BLOCK;
    uint32_t frames = (uint32_t)(((uint64_t)s.live.prof.beat * s.live.spp_q8) >> 8);
    for (uint32_t f = 0; f < frames; f += PET_AUDIO_BLOCK) pet_seq_process(&s, PET_AUDIO_BLOCK, sink, &k);
}

/* Song form: a teen sings AABA. With no mutation, the last A is the first A again, the B is new, the song
 * ends on its home note after the form, and a baby's song is shorter. Every genre's song ends. */
typedef struct { Sink k; uint32_t bar; uint8_t mel[24][32]; uint8_t n[24]; } FormSink;
static PetSeq *form_seq;
static void form_sink(void *ctx, const PetSeqEvent *e)
{
    FormSink *f = (FormSink *)ctx;
    sink(&f->k, e);
    if (e->type == PET_EV_NOTE_ON && e->lane == PET_LANE_MELODY && form_seq->bar < 24 && f->n[form_seq->bar] < 32)
        f->mel[form_seq->bar][f->n[form_seq->bar]++] = e->note;
}
static uint32_t sing_one(uint8_t genre, uint8_t growth, uint8_t chaos, FormSink *f)
{
    static PetSeq s; PetSeqControl c; uint32_t b, start = 0, end = 0; int was = 0;
    memset(f, 0, sizeof *f);
    pet_seq_init(&s, 1234);
    pet_seq_control_defaults(&c);
    c.genre = genre; c.growth = growth; c.chaos = chaos; c.bpm = 140;
    pet_seq_apply(&s, &c);
    form_seq = &s;
    f->k.nframes = PET_AUDIO_BLOCK;
    pet_seq_inspire_now(&s);
    for (b = 0; b < 200000 && !end; b++) {
        pet_seq_process(&s, PET_AUDIO_BLOCK, form_sink, f);
        if (s.st_singing && !was) start = s.bar;
        if (!s.st_singing && was) end = s.bar;
        was = s.st_singing;
    }
    return end ? end - start : 0;
}
static int same_bar(const FormSink *f, int a, int b)
{
    return f->n[a] == f->n[b] && f->n[a] && !memcmp(f->mel[a], f->mel[b], f->n[a]);
}
static void test_form(void)
{
    static FormSink f; uint32_t bars; int g;
    printf("[song form]\n");
    bars = sing_one(GENRE_NONE, 1, 0, &f);
    CHECK(bars == 9, "teen song: AABA of 2 bars and a last bar home (got %u bars)", (unsigned)bars);
    CHECK(same_bar(&f, 0, 6) && same_bar(&f, 1, 7), "the last A is the first A");
    CHECK(!same_bar(&f, 0, 4), "the B is a different tune");
    CHECK(f.n[8] == 1, "the last bar is one held note (got %u)", f.n[8]);
    CHECK(hanging(&f.k) == 0, "teen song: nothing left sounding (%u)", (unsigned)hanging(&f.k));
    bars = sing_one(GENRE_NONE, 0, 0, &f);
    CHECK(bars == 5, "baby song: a tune, its echo, home (got %u bars)", (unsigned)bars);
    for (g = 1; g < GENRE_COUNT; g++) {
        bars = sing_one((uint8_t)g, 2, 48, &f);
        printf("  %s: %u bars\n", genre_name[g], (unsigned)bars);
        CHECK(bars >= 6 && bars <= 14, "%s: song of %u bars", genre_name[g], (unsigned)bars);
    }
}

/* Ear fatigue: playing on for 96 bars, no genre plays the same bar (or 2- or 4-bar phrase) more than 4 times running */
static uint32_t bar_hash[96];
static void fatigue_sink(void *ctx, const PetSeqEvent *e)
{
    FormSink *f = (FormSink *)ctx;
    sink(&f->k, e);
    if (e->type == PET_EV_NOTE_ON && e->lane <= PET_LANE_HARMONY && form_seq->bar < 96)
        bar_hash[form_seq->bar] = bar_hash[form_seq->bar] * 131u + e->note + 1u;
}
static void test_fatigue(void)
{
    static PetSeq s; static FormSink f; PetSeqControl c; int g;
    printf("[ear fatigue]\n");
    for (g = 0; g < GENRE_COUNT; g++) {
        int worst = 1, per, i;
        memset(&f, 0, sizeof f); memset(bar_hash, 0, sizeof bar_hash);
        pet_seq_init(&s, 99);
        pet_seq_control_defaults(&c);
        c.genre = (uint8_t)g; c.growth = 2; c.run_mode = PET_RUN_CONTINUOUS; c.turing_len = 16; c.bpm = 140; c.chaos = 0;   /* the worst case: no mutation at all */
        pet_seq_apply(&s, &c);
        form_seq = &s; f.k.nframes = PET_AUDIO_BLOCK;
        while (s.bar < 96) pet_seq_process(&s, PET_AUDIO_BLOCK, fatigue_sink, &f);
        for (per = 1; per <= 4; per *= 2) {
            int stretch = 0;
            for (i = 4 + per; i < 96; i++) {
                if (bar_hash[i] && bar_hash[i] == bar_hash[i - per]) {
                    stretch++;
                    if ((stretch + per) / per > worst) worst = (stretch + per) / per;
                } else stretch = 0;
            }
        }
        printf("  %-15s most plays in a row: %d (breaks %u)\n", genre_name[g], worst, (unsigned)s.st_breaks);
        CHECK(worst <= 4, "%s: a phrase played %d times running", genre_name[g], worst);
    }
}

/* Chords: named from pitch classes (the bass wins a tie), built from a mode's own notes */
static uint16_t pcs(const int *n, int k) { uint16_t m = 0; for (int i = 0; i < k; i++) m |= (uint16_t)(1u << (n[i] % 12)); return m; }
static int named(const int *n, int k, int want_root, int want_q)
{
    uint8_t r = 99, q = 99;
    return pet_chord_name(pcs(n, k), (uint8_t)(n[0] % 12), &r, &q) && r == want_root && q == want_q;
}
static void test_chords(void)
{
    printf("[chords]\n");
    { int n[] = {0, 4, 7};      CHECK(named(n, 3, 0, CHORD_MAJ), "C E G: C"); }
    { int n[] = {4, 7, 12};     CHECK(named(n, 3, 0, CHORD_MAJ), "E G C (first inversion): still C"); }
    { int n[] = {9, 12, 16, 19}; CHECK(named(n, 4, 9, CHORD_MIN7), "A C E G: Am7"); }
    { int n[] = {7, 11, 14, 17}; CHECK(named(n, 4, 7, CHORD_DOM7), "G B D F: G7"); }
    { int n[] = {11, 14, 17, 21}; CHECK(named(n, 4, 11, CHORD_HALFDIM7), "B D F A: Bm7b5"); }
    { int n[] = {0, 3, 6, 9};   CHECK(named(n, 4, 0, CHORD_DIM7), "C Eb Gb A: Cdim7"); }
    { int n[] = {0, 7};         CHECK(named(n, 2, 0, CHORD_FIVE), "C G: C5"); }
    { int n[] = {0, 2, 7};      CHECK(named(n, 3, 0, CHORD_SUS2), "C D G over C: Csus2"); }
    { int n[] = {0, 4, 11};     CHECK(named(n, 3, 0, CHORD_MAJ7), "C E B (a shell): Cmaj7"); }
    { int n[] = {0, 1, 2};      uint8_t r, q; CHECK(!pet_chord_name(pcs(n, 3), 0, &r, &q), "C C# D: not a chord"); }
    CHECK(pet_chord_in_mode(0, PET_MODE_DORIAN, 3, 3) == (1u << 5 | 1u << 9 | 1u << 0), "C Dorian's IV: F major");
    CHECK(pet_chord_in_mode(0, PET_MODE_IONIAN, 4, 4) == (1u << 7 | 1u << 11 | 1u << 2 | 1u << 5), "C major's V7: G B D F");
    CHECK(pet_pc_degree(0, PET_MODE_MIXOLYDIAN, 10) == 6 && pet_pc_degree(0, PET_MODE_IONIAN, 10) == -1, "Bb: Mixolydian's bVII, not in Ionian");
    {   /* a baby's song walks its two chords (Dorian: i and IV) */
        static PetSeq s; static Sink k; PetSeqControl c; int saw0 = 0, saw3 = 0, b;
        memset(&k, 0, sizeof k); k.nframes = PET_AUDIO_BLOCK;
        pet_seq_init(&s, 5); pet_seq_control_defaults(&c);
        c.genre = GENRE_NONE; c.growth = 0; c.day_mode = PET_MODE_DORIAN; c.run_mode = PET_RUN_CONTINUOUS;
        pet_seq_apply(&s, &c);
        for (b = 0; b < 3000; b++) {
            pet_seq_process(&s, PET_AUDIO_BLOCK, sink, &k);
            if (s.st_chord == 0) saw0 = 1;
            if (s.st_chord == 3) saw3 = 1;
        }
        CHECK(saw0 && saw3, "a baby's Dorian song: i and IV");
    }
}

int main(void)
{
    printf("sizeof(PetSeq)=%u bytes, sizeof(PetSeqShadow)=%u, sizeof(PetSeqEvent)=%u\n",
           (unsigned)sizeof(PetSeq), (unsigned)sizeof(PetSeqShadow), (unsigned)sizeof(PetSeqEvent));
    test_euclid();
    test_music();
    test_genres();
    test_lock();
    test_form();
    test_fatigue();
    test_chords();
    test_inspiration();
    test_metal();
    test_frenzy_and_thump();
    printf("[demo]\n");
    demo_bar(GENRE_JAZZ_CAT);
    demo_bar(GENRE_VELVET_CROONER);
    printf(fails ? "\n%d FAILURES\n" : "\nALL TESTS PASSED\n", fails);
    return fails != 0;
}
