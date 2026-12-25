/* Public-API regression tests for MIDP ToneControl version 1. */
#include "vkvm_synth.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RATE 8000
#define CHECK(x) do { if (!(x)) { \
    fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__, #x); \
    return 1; } } while (0)

typedef struct { vkvm_synth *s; void *arena; } player;

static int init(player *p, int rate) {
    size_t n = vkvm_synth_arena_size(8);
    p->arena = malloc(n);
    if (!p->arena) return -1;
    p->s = vkvm_synth_create(rate, 1, 8, p->arena, n);
    return p->s ? 0 : -1;
}

static void fini(player *p) { free(p->arena); }

static int load(player *p, const unsigned char *seq, size_t len) {
    return vkvm_synth_load_tone_seq(p->s, seq, len);
}

/* Render one frame at a time so completion gives an exact, block-size-independent length. */
static size_t capture(player *p, short *out, size_t cap) {
    size_t i;
    vkvm_synth_start(p->s, 1);
    for (i = 0; i < cap; ++i) {
        vkvm_synth_render(p->s, out + i, 1);
        if (vkvm_synth_finished(p->s)) return i + 1;
    }
    return 0;
}

static int same_pcm(const unsigned char *a, size_t na,
                    const unsigned char *b, size_t nb) {
    short x[40000], y[40000];
    player p, q;
    size_t nx, ny;
    if (na > sizeof(x) / sizeof(x[0]) || nb > sizeof(y) / sizeof(y[0])) return 0;
    if (init(&p, RATE) || init(&q, RATE)) return 0;
    if (load(&p, a, na) || load(&q, b, nb)) { fini(&p); fini(&q); return 0; }
    nx = capture(&p, x, sizeof(x) / sizeof(x[0]));
    ny = capture(&q, y, sizeof(y) / sizeof(y[0]));
    fini(&p); fini(&q);
    return nx && nx == ny && memcmp(x, y, nx * sizeof(short)) == 0;
}

static int test_quarter_note_and_repeats(void) {
    /* duration 16 at resolution 64 and default tempo 30 is a 500ms quarter note. */
    static const unsigned char quarter[] = { 0xfe, 1, 60, 16 };
    static const unsigned char repeat2[] = { 0xfe,1, 0xf7,2,60,2 };
    static const unsigned char repeated[] = { 0xfe,1,60,2,60,2 };
    static const unsigned char repeat127[] = { 0xfe,1, 0xf7,127,60,1 };
    unsigned char many[2 + 2 * 127];
    player p;
    short pcm[11000];
    size_t n;
    CHECK(init(&p, RATE) == 0);
    CHECK(load(&p, quarter, sizeof(quarter)) == 0);
    n = capture(&p, pcm, sizeof(pcm)/sizeof(pcm[0]));
    CHECK(n == 4000);
    CHECK(vkvm_synth_position_ms(p.s) == 500);
    fini(&p);
    CHECK(same_pcm(repeat2, sizeof(repeat2), repeated, sizeof(repeated)));
    many[0] = 0xfe; many[1] = 1;
    for (n = 0; n < 127; ++n) { many[2 + 2*n] = 60; many[3 + 2*n] = 1; }
    CHECK(same_pcm(repeat127, sizeof(repeat127), many, sizeof(many)));
    return 0;
}

static int test_timing_extremes_and_fractional_units(void) {
    static const unsigned char fastest[] = {
        0xfe,1,0xfd,127,0xfc,127,60,127
    };
    static const unsigned char slowest[] = {
        0xfe,1,0xfd,5,0xfc,1,60,1
    };
    player p;
    short pcm[17000];
    short slow_pcm[12000];
    size_t i, n;
    CHECK(init(&p, RATE) == 0);
    CHECK(load(&p, fastest, sizeof(fastest)) == 0);
    n = capture(&p, pcm, sizeof(pcm)/sizeof(pcm[0]));
    CHECK(n == 3779); /* floor(8,000 * 127 * 60 / (127 * 127)) */
    fini(&p);

    CHECK(init(&p, 1000) == 0);
    CHECK(load(&p, slowest, sizeof(slowest)) == 0);
    n = capture(&p, slow_pcm, sizeof(slow_pcm)/sizeof(slow_pcm[0]));
    CHECK(n == 12000); /* 1,000 * 1 * 60 / (1 * 5) */
    fini(&p);

    /* Volume controls between fractional notes must preserve the timing remainder. */
    {
        unsigned char seq[2 + 4 + 4 * 127];
        seq[0] = 0xfe; seq[1] = 1; seq[2] = 0xfd; seq[3] = 30;
        seq[4] = 0xfc; seq[5] = 127;
        for (i = 0; i < 127; ++i) {
            seq[6 + 4*i] = 60; seq[7 + 4*i] = 1;
            seq[8 + 4*i] = 0xf8; seq[9 + 4*i] = (unsigned char) (i % 101);
        }
        CHECK(init(&p, RATE) == 0);
        CHECK(load(&p, seq, sizeof(seq)) == 0);
        n = capture(&p, pcm, sizeof(pcm)/sizeof(pcm[0]));
        CHECK(n == 16000);
        fini(&p);
    }
    return 0;
}

static size_t render_fixed(vkvm_synth *s, short *out, size_t total, size_t chunk) {
    size_t done = 0;
    vkvm_synth_start(s, 1);
    while (done < total) {
        size_t n = total - done;
        if (n > chunk) n = chunk;
        vkvm_synth_render(s, out + done, n);
        done += n;
    }
    return done;
}

static int test_render_buffer_sizes(void) {
    static const unsigned char quarter[] = { 0xfe,1,60,16 };
    short one[4000], a[4000], b[4000];
    player p, q, r;
    size_t n;
    CHECK(init(&p, RATE) == 0 && init(&q, RATE) == 0 && init(&r, RATE) == 0);
    CHECK(load(&p, quarter, sizeof(quarter)) == 0);
    CHECK(load(&q, quarter, sizeof(quarter)) == 0);
    CHECK(load(&r, quarter, sizeof(quarter)) == 0);
    n = capture(&p, one, sizeof(one)/sizeof(one[0]));
    CHECK(n == 4000);
    CHECK(render_fixed(q.s, a, 4000, 17) == 4000);
    CHECK(render_fixed(r.s, b, 4000, 256) == 4000);
    CHECK(memcmp(one, a, sizeof(one)) == 0);
    CHECK(memcmp(one, b, sizeof(one)) == 0);
    fini(&p); fini(&q); fini(&r);
    return 0;
}

static int test_blocks_and_inline(void) {
    /* Definitions are inert; calls expand in place and volume changes flow out. */
    static const unsigned char block[] = {
        0xfe,1, 0xfb,7,60,2,0xfa,7, 0xf9,7,62,2
    };
    static const unsigned char inline_seq[] = { 0xfe,1,60,2,62,2 };
    static const unsigned char nested[] = {
        0xfe,1, 0xfb,0,60,2,0xfa,0, 0xfb,127,0xf9,0,0xfa,127, 0xf9,127
    };
    static const unsigned char nested_inline[] = { 0xfe,1,60,2 };
    /* The second block 0 binds its call to the earlier completed definition. */
    static const unsigned char redefined[] = {
        0xfe,1, 0xfb,0,60,2,0xfa,0, 0xfb,0,0xf9,0,62,2,0xfa,0, 0xf9,0
    };
    static const unsigned char redefined_inline[] = { 0xfe,1,60,2,62,2 };
    static const unsigned char volume_block[] = {
        0xfe,1,0xfb,4,0xf8,50,60,2,0xfa,4,0xf9,4,62,2
    };
    static const unsigned char volume_inline[] = { 0xfe,1,0xf8,50,60,2,62,2 };
    static unsigned char long_redefinition[10 + 6 * 1100];
    static unsigned char long_inline[2 + 2];
    size_t p = 0, q = 0, i;
    CHECK(same_pcm(block, sizeof(block), inline_seq, sizeof(inline_seq)));
    CHECK(same_pcm(nested, sizeof(nested), nested_inline, sizeof(nested_inline)));
    CHECK(same_pcm(redefined, sizeof(redefined), redefined_inline, sizeof(redefined_inline)));
    CHECK(same_pcm(volume_block, sizeof(volume_block), volume_inline, sizeof(volume_inline)));
    long_redefinition[p++] = 0xfe; long_redefinition[p++] = 1;
    long_redefinition[p++] = 0xfb; long_redefinition[p++] = 0;
    long_redefinition[p++] = 60; long_redefinition[p++] = 1;
    long_redefinition[p++] = 0xfa; long_redefinition[p++] = 0;
    for (i = 0; i < 1100; ++i) {
        long_redefinition[p++] = 0xfb; long_redefinition[p++] = 0;
        long_redefinition[p++] = 0xf9; long_redefinition[p++] = 0;
        long_redefinition[p++] = 0xfa; long_redefinition[p++] = 0;
    }
    long_redefinition[p++] = 0xf9; long_redefinition[p++] = 0;
    long_inline[q++] = 0xfe; long_inline[q++] = 1;
    for (i = 0; i < 1; ++i) {
        long_inline[q++] = 60; long_inline[q++] = 1;
    }
    CHECK(same_pcm(long_redefinition, p, long_inline, q));
    return 0;
}

static int test_historical_block_summaries(void) {
    /* Block 1 binds block 2 while block 2 is control-only; a later timed redefinition
       of ID 2 must not turn the earlier call into a timed call. */
    static const unsigned char historical[] = {
        0xfe,1,
        0xfb,2,0xf8,50,0xfa,2,
        0xfb,1,0xf9,2,0xfa,1,
        0xfb,2,62,1,0xfa,2,
        0xf9,1
    };
    static const unsigned char equivalent[] = { 0xfe,1,0xf8,50 };
    player p, q;
    short x[256], y[256];
    CHECK(init(&p, RATE) == 0 && init(&q, RATE) == 0);
    CHECK(load(&p, historical, sizeof(historical)) == 0);
    CHECK(load(&q, equivalent, sizeof(equivalent)) == 0);
    vkvm_synth_start(p.s, -1); vkvm_synth_start(q.s, -1);
    CHECK(vkvm_synth_render(p.s, x, 256) == 256);
    CHECK(vkvm_synth_render(q.s, y, 256) == 256);
    CHECK(!vkvm_synth_finished(p.s) && !vkvm_synth_finished(q.s));
    CHECK(memcmp(x, y, sizeof(x)) == 0);
    fini(&p); fini(&q);
    return 0;
}

static int test_rest_and_zero_volume_pcm(void) {
    static const unsigned char note_rest_note[] = {
        0xfe,1,60,16,0xff,16,60,16
    };
    static const unsigned char zero_volume[] = { 0xfe,1,0xf8,0,60,16 };
    player p;
    short pcm[12000];
    size_t i, n;
    CHECK(init(&p, RATE) == 0);
    CHECK(load(&p, note_rest_note, sizeof(note_rest_note)) == 0);
    n = capture(&p, pcm, sizeof(pcm)/sizeof(pcm[0]));
    CHECK(n == 12000);
    for (i = 4000; i < 8000; ++i) CHECK(pcm[i] == 0);
    CHECK(load(&p, zero_volume, sizeof(zero_volume)) == 0);
    n = capture(&p, pcm, sizeof(pcm)/sizeof(pcm[0]));
    CHECK(n == 4000);
    for (i = 0; i < n; ++i) CHECK(pcm[i] == 0);
    fini(&p);
    return 0;
}

static int test_rewind_loop_and_stop(void) {
    static const unsigned char short_note[] = { 0xfe,1,60,2 };
    player p;
    short first[500], second[500], looped[1000];
    size_t n, i;
    CHECK(init(&p, RATE) == 0);
    CHECK(load(&p, short_note, sizeof(short_note)) == 0);
    n = capture(&p, first, sizeof(first)/sizeof(first[0]));
    CHECK(n == 500);
    vkvm_synth_rewind(p.s);
    n = capture(&p, second, sizeof(second)/sizeof(second[0]));
    CHECK(n == 500 && memcmp(first, second, n * sizeof(short)) == 0);

    vkvm_synth_rewind(p.s);
    vkvm_synth_start(p.s, 2);
    for (i = 0; i < sizeof(looped)/sizeof(looped[0]); ++i) {
        vkvm_synth_render(p.s, looped + i, 1);
        if (vkvm_synth_finished(p.s)) break;
    }
    CHECK(i == 999 && vkvm_synth_finished(p.s));
    CHECK(memcmp(looped, first, sizeof(first)) == 0);
    CHECK(memcmp(looped + 500, first, sizeof(first)) == 0);

    vkvm_synth_start(p.s, -1);
    vkvm_synth_render(p.s, looped, 32);
    vkvm_synth_stop(p.s);
    CHECK(vkvm_synth_render(p.s, looped, 1) == 1);
    fini(&p);
    return 0;
}

static int test_midi_and_play_tone_regression(void) {
    static const unsigned char midi[] = {
        'M','T','h','d',0,0,0,6, 0,0, 0,1, 0,96,
        'M','T','r','k',0,0,0,12,
        0,0x90,60,100, 96,0x80,60,0, 0,0xff,0x2f,0
    };
    player baseline, overlay;
    short a[4000], b[4000];
    size_t na, i;
    CHECK(init(&baseline, RATE) == 0 && init(&overlay, RATE) == 0);
    CHECK(vkvm_synth_load_midi(baseline.s, midi, sizeof(midi)) == 0);
    CHECK(vkvm_synth_load_midi(overlay.s, midi, sizeof(midi)) == 0);
    na = capture(&baseline, a, sizeof(a)/sizeof(a[0]));
    CHECK(na == 4000);
    CHECK(vkvm_synth_play_tone(overlay.s, 72, 100, 90) == 0);
    vkvm_synth_start(overlay.s, 1);
    for (i = 0; i < 4000; ++i) {
        vkvm_synth_render(overlay.s, b + i, 1);
        if (vkvm_synth_finished(overlay.s)) break;
    }
    CHECK(i == 3999 && vkvm_synth_finished(overlay.s));
    fini(&baseline); fini(&overlay);
    return 0;
}

static int test_exponential_control_graph(void) {
    /* 128 legal definitions expand to 2^127 zero-time SET_VOLUME events. */
    unsigned char seq[2 + 6 + 127 * 8 + 2];
    player p;
    short pcm[256];
    size_t n = 0;
    int id;
    seq[n++] = 0xfe; seq[n++] = 1;
    seq[n++] = 0xfb; seq[n++] = 0;
    seq[n++] = 0xf8; seq[n++] = 45;
    seq[n++] = 0xfa; seq[n++] = 0;
    for (id = 1; id < 128; ++id) {
        seq[n++] = 0xfb; seq[n++] = (unsigned char) id;
        seq[n++] = 0xf9; seq[n++] = (unsigned char) (id - 1);
        seq[n++] = 0xf9; seq[n++] = (unsigned char) (id - 1);
        seq[n++] = 0xfa; seq[n++] = (unsigned char) id;
    }
    seq[n++] = 0xf9; seq[n++] = 127;
    CHECK(init(&p, RATE) == 0);
    CHECK(load(&p, seq, n) == 0);
    vkvm_synth_start(p.s, -1);
    CHECK(vkvm_synth_render(p.s, pcm, sizeof(pcm)/sizeof(pcm[0])) == 256);
    CHECK(!vkvm_synth_finished(p.s));
    vkvm_synth_stop(p.s);
    CHECK(vkvm_synth_render(p.s, pcm, 1) == 1);
    fini(&p);
    return 0;
}

static int test_control_only_does_not_hang(void) {
    static const unsigned char volume_only[] = { 0xfe,1,0xf8,45 };
    static const unsigned char control_block_then_main[] = {
        0xfe,1,0xfb,0,0xf8,45,0xfa,0,60,1
    };
    player p;
    short pcm[256];
    size_t i;
    CHECK(init(&p, RATE) == 0);
    CHECK(load(&p, volume_only, sizeof(volume_only)) == 0);
    vkvm_synth_start(p.s, -1);
    /* A control-only infinite-looping main must still return from render promptly. */
    CHECK(vkvm_synth_render(p.s, pcm, sizeof(pcm)/sizeof(pcm[0])) == 256);
    CHECK(!vkvm_synth_finished(p.s));
    vkvm_synth_stop(p.s);
    CHECK(vkvm_synth_render(p.s, pcm, 1) == 1);
    CHECK(load(&p, control_block_then_main, sizeof(control_block_then_main)) == 0);
    vkvm_synth_start(p.s, 1);
    for (i = 0; i < sizeof(pcm)/sizeof(pcm[0]); ++i) {
        CHECK(vkvm_synth_render(p.s, pcm + i, 1) == 1);
        if (vkvm_synth_finished(p.s)) break;
    }
    CHECK(i < sizeof(pcm)/sizeof(pcm[0]));
    fini(&p);
    return 0;
}

static int test_invalid_keeps_prior_clip(void) {
    static const unsigned char valid[] = { 0xfe,1,60,2,62,2 };
    static const unsigned char invalid[] = { 0xfe,1,0xf9,4 };
    player a, b;
    short x[40000], y[40000];
    size_t nx, ny;
    CHECK(init(&a, RATE) == 0 && init(&b, RATE) == 0);
    CHECK(load(&a, valid, sizeof(valid)) == 0);
    CHECK(load(&b, valid, sizeof(valid)) == 0);
    CHECK(load(&a, invalid, sizeof(invalid)) != 0);
    nx = capture(&a, x, sizeof(x)/sizeof(x[0]));
    ny = capture(&b, y, sizeof(y)/sizeof(y[0]));
    CHECK(nx && nx == ny && memcmp(x, y, nx * sizeof(short)) == 0);
    fini(&a); fini(&b);
    return 0;
}

/* No drain during the burst, regardless of how fast the audio thread would run. */
static int test_volume_burst(void) {
    static const unsigned char seq[] = { 0xfe, 1, 69, 16 };
    player p, reference;
    short actual[256], full[256];
    int i, audible = 0;
    CHECK(init(&p, RATE) == 0 && init(&reference, RATE) == 0);
    CHECK(load(&p, seq, sizeof(seq)) == 0 && load(&reference, seq, sizeof(seq)) == 0);
    vkvm_synth_set_volume(p.s, 0);
    vkvm_synth_start(p.s, 1);
    vkvm_synth_start(reference.s, 1);
    vkvm_synth_render(p.s, actual, 256);
    vkvm_synth_render(reference.s, full, 256);
    for (i = 0; i < 256; ++i) {
        CHECK(actual[i] == 0);
        audible |= full[i] != 0;
    }
    CHECK(audible);
    for (i = 0; i < 256; ++i) vkvm_synth_set_volume(p.s, (i & 1) * 100);
    vkvm_synth_set_volume(p.s, 30);
    vkvm_synth_render(p.s, actual, 256);
    vkvm_synth_render(reference.s, full, 256);
    for (i = 0; i < 256; ++i) CHECK(actual[i] == full[i] * 30 / 100);
    fini(&p);
    fini(&reference);
    return 0;
}

static int test_bad_grammar(void) {
    static const struct { unsigned char b[10]; size_t n; } bad[] = {
        {{0xfe,2,60,1},4},                 /* unsupported version */
        {{0xfe,1},2},                       /* no main events */
        {{0xfe,1,0xfd},3},                  /* truncated TEMPO */
        {{0xfe,1,0xfc},3},                  /* truncated RESOLUTION */
        {{0xfe,1,0xf7,1,60,1},6},           /* repeat multiplier below 2 */
        {{0xfe,1,0xfb,3,60,1},6},           /* unterminated definition */
        {{0xfe,1,0xfa,3,60,1},6},           /* unmatched BLOCK_END */
        {{0xfe,1,0xf9,3,60,1},6},           /* undefined/forward block call */
        {{0xfe,1,60,1,0xfd,4},6},           /* TEMPO after main sequence starts */
        {{0xfe,1,0xfc,0,60,1},6},           /* resolution zero */
        {{0xfe,1,0xfd,4,0xfc,64,60,1},8},   /* TEMPO below legal minimum */
        {{0xfe,1,0xfd,128,60,1},6},         /* TEMPO above legal maximum */
        {{0xfe,1,0xfc,128,60,1},6},         /* RESOLUTION above legal maximum */
        {{0xfe,1,0xfb,128,60,1,0xfa,60,1},9}, /* block number outside range */
        {{0xfe,1,0xf8,101,60,1},6},         /* volume above 100 */
        {{0xfe,1,60,0},4},                  /* duration zero */
        {{0xfe,1,60},3},                    /* truncated tone event */
        {{0xfe,1,0xf6,0,60,1},6},           /* unknown control */
        {{0xfe,1,0xfb,3,60,1,0xfa},7}       /* no main event after definitions */
    };
    player p;
    size_t i;
    CHECK(init(&p, RATE) == 0);
    for (i = 0; i < sizeof(bad)/sizeof(bad[0]); ++i)
        CHECK(load(&p, bad[i].b, bad[i].n) != 0);
    fini(&p);
    return 0;
}

int main(void) {
    if (test_volume_burst() || test_timing_extremes_and_fractional_units() || test_render_buffer_sizes() ||
        test_quarter_note_and_repeats() || test_blocks_and_inline() ||
        test_historical_block_summaries() ||
        test_rest_and_zero_volume_pcm() || test_rewind_loop_and_stop() ||
        test_midi_and_play_tone_regression() ||
        test_exponential_control_graph() || test_control_only_does_not_hang() ||
        test_invalid_keeps_prior_clip() ||
        test_bad_grammar()) return 1;
    puts("ToneControl public API tests passed");
    return 0;
}
