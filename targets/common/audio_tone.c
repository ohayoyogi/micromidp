/*
 * A sine wave, so that "is the amplifier wired correctly" can be answered without a
 * synthesiser, a player, or a MIDlet.
 *
 * This is the first acceptance criterion in docs/AUDIO.md -- 440Hz for ten seconds,
 * uninterrupted -- and it is deliberately reachable before W1 and W3 exist. Wiring faults
 * and driver faults are different problems, and this separates them: if the tone plays,
 * everything below the fill callback is correct and any later silence belongs above it.
 *
 * WHY A TABLE AND NOT sinf()
 *
 * The fill runs against a deadline. Nothing here should be the reason a buffer is late,
 * and a 256-entry lookup is exact enough for a test tone -- the error is inaudible
 * against a class-D amplifier's own noise floor. It also keeps this file free of libm,
 * which one target or another always turns out not to have.
 *
 * The phase is kept in fixed point for the same reason: a float accumulator drifts
 * differently on each machine, and this is a thing people compare between machines.
 */

#include "vkvm_audio.h"

/* One quarter of a sine, 0..32767, at 64 points. The other three quarters are this one
 * mirrored, which is what the index arithmetic below does. */
static const short quarter[65] = {
        0,   804,  1608,  2410,  3212,  4011,  4808,  5602,
     6393,  7179,  7962,  8739,  9512, 10278, 11039, 11793,
    12539, 13279, 14010, 14732, 15446, 16151, 16846, 17530,
    18204, 18868, 19519, 20159, 20787, 21403, 22005, 22594,
    23170, 23731, 24279, 24811, 25329, 25832, 26319, 26790,
    27245, 27683, 28105, 28510, 28898, 29268, 29621, 29956,
    30273, 30571, 30852, 31113, 31356, 31580, 31785, 31971,
    32137, 32285, 32412, 32521, 32609, 32678, 32728, 32757,
    32767
};

static short sine(unsigned int phase) {   /* phase: 0..255 over one cycle */
    unsigned int q = (phase >> 6) & 3u;
    unsigned int i = phase & 63u;

    switch (q) {
        case 0:  return  quarter[i];
        case 1:  return  quarter[64 - i];
        case 2:  return (short) -quarter[i];
        default: return (short) -quarter[64 - i];
    }
}

typedef struct {
    unsigned int phase;      /* 24.8 fixed point, wrapping at 256 */
    unsigned int step;
    short        amplitude;
} tone_state;

static tone_state tone;

size_t vkvm_audio_tone_fill(short *out, size_t frames, void *user) {
    size_t i;

    (void) user;
    for (i = 0; i < frames; i++) {
        int v = sine((tone.phase >> 8) & 255u);

        /* Scaled down: a full-scale square-ish wave into a class-D amplifier is louder
         * than anyone testing on a desk wants, and clipping would hide a real fault. */
        out[i] = (short) ((v * tone.amplitude) >> 15);
        tone.phase += tone.step;
    }
    return frames;
}

void vkvm_audio_tone_start(int rate_hz, int hz, int amplitude_pct) {
    if (rate_hz <= 0) {
        return;
    }
    if (amplitude_pct < 0)   { amplitude_pct = 0; }
    if (amplitude_pct > 100) { amplitude_pct = 100; }

    /* step is how far the 24.8 phase advances per frame for one cycle of `hz`. */
    tone.phase     = 0;
    tone.step      = (unsigned int) (((unsigned long long) hz * 256u * 256u) / (unsigned) rate_hz);
    tone.amplitude = (short) ((32767 * amplitude_pct) / 100);

    vkvm_audio_set_source(vkvm_audio_tone_fill, NULL);
}
