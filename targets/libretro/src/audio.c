/*
 * vkvm_audio.h on a machine with no second core: the fallback path in docs/AUDIO.md.
 *
 * On the boards, W2 owns a task that blocks inside the I2S driver and pulls samples at the
 * hardware's own pace. There is nothing to block on here -- libretro gives the core one
 * call per frame and expects a block of audio back -- so this implementation stores the
 * source and hands it out when retro_run asks, which makes retro_run the clock.
 *
 * THE CONSEQUENCE IS THAT SOUND STOPS WHEN THE VM DOES. A frame that takes 200ms produces
 * 200ms of nothing after 16.7ms of samples. That is not fixable at this layer and is the
 * honest difference between a core and a board with a spare core; it is also why the
 * frontend's own resampler and buffering exist.
 *
 * WHY THE SYNTH RUNS AT THE FRONTEND'S RATE. retro_get_system_av_info reports
 * VKVM_AUDIO_RATE (44100Hz unless the Makefile's AUDIO_RATE says otherwise), and a core
 * that hands over samples at a different rate does not sound slightly worse, it sounds
 * wrong -- so the synthesiser is created at that same rate rather than a default.
 */

#include "vkvm_audio.h"

#include <stddef.h>
#include <string.h>

static vkvm_audio_fill_fn fill_fn;
static void              *fill_user;
static int                opened;
static unsigned long long frames_out;
static unsigned long long underruns;

int vkvm_audio_open(int rate_hz, int channels, int buffer_ms) {
    (void) rate_hz; (void) channels; (void) buffer_ms;
    opened = 1;
    return 0;
}

void vkvm_audio_close(void) {
    opened  = 0;
    fill_fn = NULL;
}

void vkvm_audio_set_source(vkvm_audio_fill_fn fill, void *user) {
    fill_user = user;
    fill_fn   = fill;
}

void vkvm_audio_stats(unsigned long long *out_frames, unsigned long long *out_underruns) {
    if (out_frames    != NULL) { *out_frames    = frames_out; }
    if (out_underruns != NULL) { *out_underruns = underruns; }
}

void vkvm_audio_report(void) { }

/*
 * Called once per retro_run. Always fills the whole block -- a short read is silence, not a
 * short submission, because a frontend that receives fewer samples than it expected treats
 * it as the stream falling behind.
 */
size_t vkvm_audio_pump(short *out, size_t frames) {
    size_t got = 0;

    if (out == NULL || frames == 0) {
        return 0;
    }
    if (opened && fill_fn != NULL) {
        got = fill_fn(out, frames, fill_user);
    }
    if (got < frames) {
        memset(out + got, 0, (frames - got) * sizeof(short));
        if (fill_fn != NULL) {
            underruns++;
        }
    }
    frames_out += frames;
    return frames;
}
