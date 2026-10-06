/*
 * The join between the three pieces of the audio stack. Ten lines of substance, which is
 * what docs/AUDIO.md predicted the integration step would be.
 *
 * W2 (audio.c) knows how to move samples to a speaker. W1 (synth.c) knows how to make
 * them. W3 (multimedia.c) knows what a Player is. None of the three includes another's
 * source, and this file is the only place all three names appear together.
 *
 * A BOARD WITH NO AMPLIFIER TAKES THE SAME PATH. vkvm_audio_open() returning -1 is a normal
 * outcome (rule 6), and the synthesiser is then not created and MMAPI is attached to
 * nothing -- which leaves every Player working and silent rather than failing. The caller
 * does not need to know which kind of board it is on.
 */

#include "vkvm_audio.h"
#include "vkvm_audio_synth.h"
#include "vkvm_log.h"
#include "vkvm_media.h"
#include "vkvm_synth.h"

#ifndef VKVM_AUDIO_RATE
#define VKVM_AUDIO_RATE 22050
#endif

#ifndef VKVM_SYNTH_VOICES
#define VKVM_SYNTH_VOICES 8
#endif

/*
 * The arena, as a static array rather than a call to vkvm_synth_arena_size().
 *
 * That function is not a constant expression, and this must not be a malloc (rule 3), so
 * the size is written down and CHECKED at startup instead of being derived. Being wrong is
 * therefore a message at boot rather than a corruption: the current eight-voice layout
 * needs 14,576 bytes on a 64-bit host and 14,448 bytes on the 32-bit target build,
 * including the fixed 8KB clip buffer and ToneControl call stack. The 15,360-byte
 * reservation leaves startup headroom for alignment and layout changes.
 */
#ifndef VKVM_SYNTH_ARENA_BYTES
#define VKVM_SYNTH_ARENA_BYTES 15360
#endif

/*
 * A union rather than a bare array, so the base is aligned for the widest type the
 * synthesiser puts in it. A plain unsigned char[] is only guaranteed byte alignment, and
 * vkvm_synth_create() now refuses a misaligned base -- which is better than the alternative
 * on the two targets where an unaligned word is a fault rather than a slowdown.
 */
static union {
    unsigned char bytes[VKVM_SYNTH_ARENA_BYTES];
    long long     align;
} arena;

static vkvm_synth   *synth;

/* vkvm_audio_fill_fn takes a void*, vkvm_synth_render takes a vkvm_synth*. */
static size_t fill_from_synth(short *out, size_t frames, void *user) {
    return vkvm_synth_render((vkvm_synth *) user, out, frames);
}

int vkvm_audio_synth_start(void) {
    size_t need = vkvm_synth_arena_size(VKVM_SYNTH_VOICES);

    if (vkvm_audio_open(VKVM_AUDIO_RATE, 1, 40) != 0) {
        vkvm_log_printf("[vkvm] audio: no output on this board; MIDlets will be silent\n");
        vkvm_media_attach(NULL);
        return -1;
    }
    if (need > sizeof(arena.bytes)) {
        vkvm_log_printf("[vkvm] audio: synth needs %u bytes, VKVM_SYNTH_ARENA_BYTES is %u\n",
                        (unsigned) need, (unsigned) sizeof(arena.bytes));
        vkvm_media_attach(NULL);
        return -1;
    }
    synth = vkvm_synth_create(VKVM_AUDIO_RATE, 1, VKVM_SYNTH_VOICES,
                              arena.bytes, sizeof(arena.bytes));
    if (synth == NULL) {
        vkvm_log_printf("[vkvm] audio: synth would not start\n");
        vkvm_media_attach(NULL);
        return -1;
    }

    vkvm_audio_set_source(fill_from_synth, synth);
    vkvm_media_attach(synth);
    vkvm_log_printf("[vkvm] audio: %d voices at %d Hz, %u bytes of arena\n",
                    VKVM_SYNTH_VOICES, VKVM_AUDIO_RATE, (unsigned) need);

#ifdef VKVM_AUDIO_SELFTEST
    /*
     * Three notes, straight into the synthesiser, before MIDP exists.
     *
     * A diagnostic build only. It answers one question that listening to a MIDlet cannot:
     * whether the synthesiser itself produces clean audio ON THIS PROCESSOR. If these are
     * three clear tones then the synthesiser and the whole transport are sound and any
     * problem is above them, in MMAPI or in the clip; if these are noise, nothing above
     * matters yet. Everything developed on the host is identical here, so this is the only
     * place the answer can differ.
     */
    vkvm_log_printf("[vkvm] audio: SELFTEST -- three notes through the synthesiser\n");
    vkvm_synth_play_tone(synth, 60, 400, 90);
    vkvm_synth_play_tone(synth, 64, 400, 90);
    vkvm_synth_play_tone(synth, 67, 400, 90);
#endif
    return 0;
}

void vkvm_audio_synth_stop(void) {
    vkvm_media_attach(NULL);
    vkvm_audio_set_source(NULL, NULL);
    vkvm_audio_close();
    synth = NULL;
}
