/*
 * I2S out, on the ESP32-S3. The first half of W2 in docs/AUDIO.md.
 *
 * WHAT THIS IS AND IS NOT
 *
 * It is vkvm_audio.h and nothing else: a sample rate and a callback that fills a buffer.
 * It knows nothing about MIDI, players, volume or looping, and it does not know what a
 * MIDlet is. The synthesiser (W1) and MMAPI (W3) sit above it and are not needed to make
 * a sound -- which is the point of the split, and why "440Hz for ten seconds" is an
 * acceptance criterion on its own.
 *
 * IT DOES NOT USE CORE 1 YET. The rest of W2 moves the fill onto the second core along
 * with the LED heartbeat and the key scan; until then the driver's own task does it. That
 * is a smaller change than it sounds because the callback contract does not move.
 *
 * THE PART SPECIFIC TO A MAX98357A
 *
 * It is an amplifier with an I2S input, so it takes three wires and drives a speaker
 * directly -- no DAC and no second amplifier. Two of its other pins decide whether it
 * makes any sound at all, and both are easy to leave floating:
 *
 *   SD    Not just shutdown. The voltage on it selects the channel: below about 0.16V is
 *         shutdown, and above that a divider chooses (L+R)/2, right, or left.
 *
 *         BREAKOUT BOARDS USUALLY PULL IT UP, so it is NOT floating-is-shutdown on them --
 *         measured on the Waveshare ESP32-S3-Nano rig it sits at 1.65V with a 3.25V supply,
 *         which is above the 1.4V threshold and therefore selects LEFT. A bare chip with a
 *         genuinely floating SD is a different matter and does stay shut down.
 *
 *   GAIN  Floating is 9dB, which is fine. Grounding it is 12dB, and to Vdd is 6dB.
 *
 * WHAT SILENCE ACTUALLY MEANT HERE
 *
 * A wire. DIN was on the wrong pin -- D10 instead of D13 -- and moving it produced sound
 * immediately with no change to this file.
 *
 * It is recorded because of how long it survived: the amplifier was powered, both speaker
 * terminals were biased at half the supply, BCLK, LRC and DIN all measured plausible mid
 * voltages, and vkvm_audio_report() showed frames leaving with no underruns. Every reading
 * was consistent with a correct rig. Two software theories were built on that -- that BCLK
 * at 32x fs was too slow, and that the slots had to be mono -- and BOTH WERE WRONG.
 *
 * A floating input pin sits at a mid voltage, so probing DIN for a sensible level does not
 * distinguish "receiving data" from "connected to nothing". The check that would have found
 * it in a minute is continuity from the header pin to the amplifier, not a voltage.
 *
 * WHY 16-BIT STEREO WHEN THE SYNTH IS MONO
 *
 * The MAX98357A picks its channel from the SD divider, so the cheapest correct thing is to
 * duplicate each sample into both slots here rather than make every caller think about it.
 * vkvm_audio_open() still reports channels as it was asked, because that is what the fill
 * callback produces.
 *
 * This is the configuration that has been heard on hardware. The 32-bit slot width below is
 * part of it and is therefore kept, but it has never been shown to be NECESSARY -- it was
 * introduced while chasing the wiring fault, and a published setup for this part works with
 * the default width. Anyone shrinking it should expect it to work and should confirm by
 * listening.
 */

#include "vkvm_audio.h"
#include "vkvm_pins.h"
#include "vkvm_log.h"

/*
 * #if, not #ifdef. A board that has no amplifier says VKVM_HAS_AUDIO 0, and that is still
 * "defined" -- the same trap VKVM_HAS_PSRAM has in vkvm_pins.h, caught here by the
 * esp32s3-zero build failing on undeclared pins.
 */
#if VKVM_HAS_AUDIO

#include <string.h>

#include "driver/i2s_std.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

/*
 * The fill callback produces mono frames; the bus carries stereo. This is the staging
 * buffer for one chunk of each, sized so that the write below blocks for a sensible
 * fraction of the buffer rather than spinning.
 */
#define CHUNK_FRAMES 256

static i2s_chan_handle_t     tx;
static vkvm_audio_fill_fn    fill_fn;
static void                 *fill_user;
static TaskHandle_t          pump;
static int                   running;
static int                   out_channels;

static unsigned long long    frames_out;
static unsigned long long    underruns;

/*
 * What the samples actually look like, since the ear cannot tell three failures apart.
 *
 * "It sounds like white noise" has at least three causes -- the amplifier hissing with
 * nothing on the wire, the synthesiser producing garbage, and the DMA repeating a stale
 * buffer -- and they are indistinguishable from the far side of a serial cable. These two
 * numbers separate them: the largest magnitude since the last report, and how many samples
 * were not zero.
 *
 *   silence   peak 0, nonzero 0            any hiss is the amplifier's own
 *   music     peak well under full scale, most samples nonzero
 *   garbage   peak pinned near 32767, essentially every sample nonzero
 */
/*
 * An output level below unity, for an amplifier that is louder than the room wants. The
 * GAIN pin of a MAX98357A moves it in 3 dB steps; this is the fine control, applied to the
 * samples as they leave. 100 is unity. Set with -DVKVM_AUDIO_LEVEL_PERCENT=50 for -6 dB.
 */
#ifndef VKVM_AUDIO_LEVEL_PERCENT
#define VKVM_AUDIO_LEVEL_PERCENT 100
#endif
#define VKVM_AUDIO_LEVEL_Q8 (VKVM_AUDIO_LEVEL_PERCENT * 256 / 100)

static int                   blk_peak;
static unsigned long long    blk_abs;     /* sum of |sample|: music is far below full scale on average */
static unsigned long         blk_nonzero;
static unsigned long         blk_total;

/*
 * The pump.
 *
 * i2s_channel_write blocks until the data is queued, so this task is asleep whenever the
 * DMA is ahead -- it does not poll. The VM runs on the other task and is not slowed by a
 * loop that is waiting on a peripheral.
 */
static void pump_task(void *arg) {
    static short mono[CHUNK_FRAMES];
    static short frame[CHUNK_FRAMES * 2];

    (void) arg;
    while (running) {
        size_t got = 0;
        size_t i;
        size_t wrote = 0;

        if (fill_fn != NULL) {
            got = fill_fn(mono, CHUNK_FRAMES, fill_user);
        }
        /*
         * A short fill is silence, not a stall.
         *
         * The source is allowed to produce less than asked -- a player between clips does
         * exactly that -- so the rest of the chunk is zeroed and the shortfall is counted.
         * Sending fewer frames instead would make the bus wait, which is the one thing
         * that turns a quiet moment into an audible click.
         */
        if (got < CHUNK_FRAMES) {
            memset(mono + got, 0, (CHUNK_FRAMES - got) * sizeof(mono[0]));
            if (fill_fn != NULL) {
                underruns++;
            }
        }
        for (i = 0; i < CHUNK_FRAMES; i++) {
#if VKVM_AUDIO_LEVEL_PERCENT != 100
            mono[i] = (short) ((mono[i] * VKVM_AUDIO_LEVEL_Q8) >> 8);
#endif
            int v = mono[i];

            if (v != 0) {
                blk_nonzero++;
                if (v < 0)        { v = -v; }
                blk_abs += (unsigned) v;
                if (v > blk_peak) { blk_peak = v; }
            }
            frame[i * 2]     = mono[i];
            frame[i * 2 + 1] = mono[i];
        }
        blk_total += CHUNK_FRAMES;
        if (i2s_channel_write(tx, frame, sizeof(frame), &wrote,
                              portMAX_DELAY) == ESP_OK) {
            frames_out += wrote / (2 * sizeof(short));
        }
    }
    vTaskDelete(NULL);
}

int vkvm_audio_open(int rate_hz, int channels, int buffer_ms) {
    i2s_chan_config_t chan = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_AUTO, I2S_ROLE_MASTER);
    i2s_std_config_t  std  = {
        .clk_cfg  = I2S_STD_CLK_DEFAULT_CONFIG((uint32_t) rate_hz),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT,
                                                        I2S_SLOT_MODE_STEREO),
        .gpio_cfg = {
            .mclk = I2S_GPIO_UNUSED,      /* the MAX98357A generates its own */
            .bclk = VKVM_PIN_I2S_BCLK,
            .ws   = VKVM_PIN_I2S_LRC,
            .dout = VKVM_PIN_I2S_DIN,
            .din  = I2S_GPIO_UNUSED,
            .invert_flags = { false, false, false },
        },
    };

    /* 32-bit slots carrying 16-bit samples: the driver left-aligns the sample and pads,
     * putting BCLK at 64x fs. See the note in the header about this not being load-bearing. */
    std.slot_cfg.slot_bit_width = I2S_SLOT_BIT_WIDTH_32BIT;

    if (running) {
        return 0;
    }
    out_channels = channels;

    /*
     * Enough DMA buffering to cover buffer_ms. The driver takes a frame count per
     * descriptor and a descriptor count, so the request is converted rather than passed
     * through -- and clamped, because the driver rejects sizes outside its own limits and
     * a rejection here would look like "no audio hardware" to the caller.
     */
    {
        int frames = (rate_hz * buffer_ms) / 1000;
        int per    = CHUNK_FRAMES;
        int count  = frames / per;

        if (count < 2)   { count = 2; }
        if (count > 8)   { count = 8; }
        chan.dma_desc_num  = (uint32_t) count;
        chan.dma_frame_num = (uint32_t) per;
    }

    if (i2s_new_channel(&chan, &tx, NULL) != ESP_OK) {
        vkvm_log_printf("[vkvm] audio: no I2S channel\n");
        return -1;
    }
    if (i2s_channel_init_std_mode(tx, &std) != ESP_OK) {
        vkvm_log_printf("[vkvm] audio: I2S init failed on BCLK %d / LRC %d / DIN %d\n",
                        VKVM_PIN_I2S_BCLK, VKVM_PIN_I2S_LRC, VKVM_PIN_I2S_DIN);
        i2s_del_channel(tx);
        tx = NULL;
        return -1;
    }
    if (i2s_channel_enable(tx) != ESP_OK) {
        vkvm_log_printf("[vkvm] audio: I2S would not start\n");
        i2s_del_channel(tx);
        tx = NULL;
        return -1;
    }

    running = 1;
    /*
     * Priority above the VM's task, because the deadline is real: miss it and the sound
     * breaks audibly, whereas the VM missing a slice is invisible. Small stack -- this
     * function calls the fill callback and one driver entry point.
     */
    if (xTaskCreate(pump_task, "vkvm_audio", 3072, NULL, 6, &pump) != pdPASS) {
        vkvm_log_printf("[vkvm] audio: no task\n");
        running = 0;
        i2s_channel_disable(tx);
        i2s_del_channel(tx);
        tx = NULL;
        return -1;
    }

    vkvm_log_printf("[vkvm] audio: I2S %d Hz, BCLK %d / LRC %d / DIN %d\n",
                    rate_hz, VKVM_PIN_I2S_BCLK, VKVM_PIN_I2S_LRC, VKVM_PIN_I2S_DIN);
    return 0;
}

/*
 * Say whether samples are actually leaving.
 *
 * The two lines printed at startup say the driver opened and that a source was installed.
 * They say nothing about whether anything is being pushed, and a silent amplifier looks
 * identical either way -- which is the position this port was in: correct-looking logs and
 * no sound, with no way to tell whether the fault was above the wire or below it.
 *
 * frames_out climbing means the DMA is consuming what the pump produces, so the samples
 * are on the wire and the fault is the amplifier or its wiring. Frozen means the pump is
 * blocked and the fault is here.
 */
void vkvm_audio_report(void) {
    unsigned long long f = frames_out, u = underruns;

    {
        int           peak = blk_peak;
        unsigned long nz   = blk_nonzero, tot = blk_total;
        unsigned long long ab;
        const char   *verdict;

        ab = blk_abs;
        blk_peak = 0; blk_nonzero = 0; blk_total = 0; blk_abs = 0;

        if (f == 0) {
            verdict = "NOTHING IS LEAVING; the fault is in this driver";
        } else if (peak == 0) {
            verdict = "silence on the wire; any hiss is the amplifier itself";
        } else if (tot > 0 && nz * 10 > tot * 9 && peak > 30000 && ab / tot > 20000) {
            verdict = "FULL SCALE AND ALWAYS ON: garbage, not audio";
        } else {
            verdict = "signal present";
        }
        vkvm_log_printf("[vkvm] audio: %llu frames, %llu underruns, "
                        "peak %d, %lu/%lu nonzero -- %s\n",
                        f, u, peak, nz, tot, verdict);
    }
}

void vkvm_audio_close(void) {
    if (!running) {
        return;
    }
    running = 0;
    /* The pump is blocked inside i2s_channel_write; disabling the channel releases it,
     * and it deletes itself. */
    i2s_channel_disable(tx);
    vTaskDelay(pdMS_TO_TICKS(20));
    i2s_del_channel(tx);
    tx   = NULL;
    pump = NULL;
}

void vkvm_audio_set_source(vkvm_audio_fill_fn fill, void *user) {
    fill_user = user;
    fill_fn   = fill;      /* last, so the pump never sees a new fn with an old user */
}

void vkvm_audio_stats(unsigned long long *out_frames, unsigned long long *out_underruns) {
    if (out_frames    != NULL) { *out_frames    = frames_out; }
    if (out_underruns != NULL) { *out_underruns = underruns; }
    (void) out_channels;
}

#else  /* VKVM_HAS_AUDIO == 0 */

/*
 * A board with no amplifier still links and still runs.
 *
 * Rule 6 in docs/AUDIO.md: not having the hardware must not be a build error or a startup
 * failure. open() reports that there is nothing, and everything above this layer is
 * expected to carry on -- which is what it already does today, since there has never been
 * any audio at all.
 */
int  vkvm_audio_open(int rate_hz, int channels, int buffer_ms) {
    (void) rate_hz; (void) channels; (void) buffer_ms;
    return -1;
}
void vkvm_audio_close(void) { }
void vkvm_audio_report(void) { }
void vkvm_audio_set_source(vkvm_audio_fill_fn fill, void *user) { (void) fill; (void) user; }
void vkvm_audio_stats(unsigned long long *f, unsigned long long *u) {
    if (f != NULL) { *f = 0; }
    if (u != NULL) { *u = 0; }
}

#endif /* VKVM_HAS_AUDIO */
