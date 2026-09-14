/*
 * The audio sink: PCM out of the board, and nothing else.
 *
 * This is deliberately the dumbest layer in the design. It knows nothing about MIDI, about
 * MMAPI, about players or volume or looping -- it knows a sample rate and a callback that
 * produces signed 16-bit frames. Everything musical lives above it (vkvm_synth.h), and
 * everything MIDP lives above that (jsr135_mmapi/multimedia.c).
 *
 * The split is what lets three people work at once: the person wiring I2S to a DAC never
 * reads the synthesiser, and the person writing the synthesiser never owns a board.
 *
 * WHY A PULL CALLBACK RATHER THAN A PUSH QUEUE
 *
 * A push API ("here are 512 frames") makes the producer responsible for timing, and the
 * producer here is a VM that stops for garbage collection. CLDC HI's collector is
 * stop-the-world and compacting (ObjectHeap.hpp:37), so a pause is not a tail-latency
 * problem to be tuned away -- it is a guaranteed, periodic, unbounded gap. Sound produced
 * on that side would break every time the heap filled.
 *
 * Pulling from the audio core inverts it: the DAC asks, the synthesiser answers, and the VM
 * is not in the path at all. A GC pause then costs nothing audible, which is the entire
 * reason this feature wants a second core (see vkvm_core1.h).
 *
 * WHY UNDERRUNS ARE COUNTED
 *
 * The same reason the panel transfer is timed rather than estimated. An underrun is audible
 * once and then gone; a counter turns "it clicked, I think?" into a number that can be
 * compared between two builds. A fill callback that cannot keep up is the expected failure
 * of this design and it should be measurable, not anecdotal.
 */

#ifndef VKVM_AUDIO_H
#define VKVM_AUDIO_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * 22050 Hz mono is the target, and it is a budget rather than a preference: at 16 bits it
 * is 43KB/s of DMA and roughly 22050 x voices multiply-accumulates per second of CPU. An
 * RP2350 has 43KB of RAM left in total (README.md), so the buffers below are sized in
 * milliseconds and the number is small on purpose.
 */
#define VKVM_AUDIO_RATE_DEFAULT 22050

/*
 * Produce frames. Called from the audio core, never from the VM core.
 *
 * MUST NOT BLOCK and MUST ALWAYS FILL: return short and the sink pads with silence and
 * counts an underrun, which is correct behaviour but audible. A fill that needs data it
 * does not have should emit silence itself rather than return short, so that the counter
 * keeps meaning "we were too slow" and not "nothing was playing".
 *
 * out holds frames * channels samples, interleaved. Returns frames written.
 */
typedef size_t (*vkvm_audio_fill_fn)(short *out, size_t frames, void *user);

/*
 * Open the device. channels is 1 or 2; buffer_ms is the total buffered depth, split into
 * blocks by the implementation.
 *
 * Returns 0, or -1 if the board has no audio output -- which every caller must tolerate,
 * because most boards this project targets do not have one wired. A silent board is a
 * board with the volume down; it is not a failure to boot. (The null player in
 * jsr135_mmapi/multimedia.c exists for exactly this reason and its comment explains what
 * happens to a MIDlet when audio setup throws instead.)
 */
int vkvm_audio_open(int rate_hz, int channels, int buffer_ms);

void vkvm_audio_close(void);

/*
 * Attach the producer. May be called before or after open, and with NULL to detach: the
 * sink emits silence whenever there is no source, so the DAC keeps running rather than
 * clicking on every start and stop.
 */
void vkvm_audio_set_source(vkvm_audio_fill_fn fill, void *user);

/*
 * frames_out  frames handed to the hardware
 * underruns   times the fill returned short and silence was substituted
 * Any argument may be NULL.
 */
void vkvm_audio_stats(unsigned long long *frames_out, unsigned long long *underruns);

/*
 * A test tone, for answering "is the amplifier wired correctly" before a synthesiser
 * exists. See targets/common/audio_tone.c and the first acceptance criterion in
 * docs/AUDIO.md. Installs itself as the source; nothing above this layer is involved.
 */
/* Print how many frames have actually left, so that "opened fine but silent" can be told
 * apart from "nothing is being pushed". See the note at the implementation. */
void vkvm_audio_report(void);

void vkvm_audio_tone_start(int rate_hz, int hz, int amplitude_pct);
size_t vkvm_audio_tone_fill(short *out, size_t frames, void *user);

#ifdef __cplusplus
}
#endif

#endif /* VKVM_AUDIO_H */
