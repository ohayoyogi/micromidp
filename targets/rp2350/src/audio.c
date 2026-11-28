/*
 * I2S out on the RP2350, through PIO and DMA. The second half of W2 in docs/AUDIO.md.
 *
 * WHAT THIS IS AND IS NOT
 *
 * It is vkvm_audio.h and nothing else: a sample rate and a callback that fills a buffer. It
 * knows nothing about MIDI, players, volume or looping, and it does not know what a MIDlet
 * is. The synthesiser and MMAPI sit above it and are not needed to make a sound, which is
 * why "440Hz for ten seconds" is an acceptance criterion on its own.
 *
 * THE SHAPE IS DIFFERENT FROM THE ESP32-S3'S AND THE CONTRACT IS THE SAME
 *
 * There the driver blocks inside i2s_channel_write() on its own task, and the blocking IS
 * the pacing. Here nothing blocks: two DMA channels are chained to each other so the stream
 * continues with no software in the path at all, and a refill job asks "has a buffer come
 * free?" a few hundred times per block and returns either way.
 *
 * That difference is what lets the refill be a core-1 job (vkvm_core1.h) rather than a
 * thread. There is no scheduler on this chip to preempt anything with, so a pump that
 * blocked would stop the heartbeat and the key scan dead.
 *
 * WHY IT HAS TO BE OFF THE VM'S CORE AT ALL
 *
 * CLDC HI's collector is stop-the-world and compacting. A pause is not a tail-latency
 * problem to be tuned away, it is a guaranteed periodic gap -- and sound produced on that
 * side breaks audibly every time the heap fills. When core 1 is not running the job falls
 * back to vkvm_core1_poll() in the slice loop, which is correct and audibly worse; the
 * underrun counter is what tells the two apart.
 *
 * THE PART SPECIFIC TO A MAX98357A
 *
 * Three wires and a speaker: no DAC, no analogue stage. Two of its other pins decide
 * whether it makes any sound at all and both are easy to leave floating --
 *
 *   SD    Not just shutdown. The voltage selects the channel: below about 0.16V is
 *         shutdown, and above that a divider chooses (L+R)/2, right, or left. Breakout
 *         boards usually pull it up, so on a module it is NOT floating-is-shutdown.
 *   GAIN  Floating is 9dB, GND is 12dB, Vdd is 6dB. GND, for a small speaker.
 *
 * -- and neither is wired to this chip. See docs/SETUP-PICO2.md.
 *
 * AND THE ONE THING THAT COST THE OTHER PORT THREE DAYS: when there is no sound, check
 * CONTINUITY from the header pin to the amplifier, not voltage. An unconnected input pin
 * sits at a plausible mid voltage, so a meter cannot tell "receiving data" from "connected
 * to nothing". The fault there was DIN one pin over, and two software theories were built
 * on the readings before anyone followed the wire.
 */

#include "vkvm_audio.h"
#include "vkvm_core1.h"
#include "vkvm_log.h"
#include "vkvm_pins.h"

#if VKVM_HAS_AUDIO

#include <string.h>

#include "hardware/clocks.h"
#include "hardware/dma.h"
#include "hardware/pio.h"
#include "pico/stdlib.h"
#include "pico/time.h"

#include "i2s.pio.h"

/*
 * Side-set pins are consecutive by construction, and the program puts BCLK first. A board
 * that says otherwise is refused here rather than at the speaker: the symptom of getting it
 * wrong is silence, which is also the symptom of six other things.
 */
#ifndef VKVM_PIN_I2S_LRC
#error "VKVM_HAS_AUDIO is 1 but the board header does not define VKVM_PIN_I2S_LRC"
#endif
#ifndef VKVM_PIN_I2S_DIN
#error "VKVM_HAS_AUDIO is 1 but the board header does not define VKVM_PIN_I2S_DIN"
#endif
#if VKVM_PIN_I2S_LRC != VKVM_PIN_I2S_BCLK + 1
#error "the PIO drives BCLK and LRCLK as a side-set pair, so VKVM_PIN_I2S_LRC must be \
VKVM_PIN_I2S_BCLK + 1. Move the wire; nothing in software can reorder them."
#endif

/*
 * The slot width, which sets BCLK.
 *
 * 32 is the default because that is the arrangement this project has actually heard come
 * out of one of these amplifiers -- the ESP32-S3 port runs 16-bit samples in 32-bit slots,
 * putting BCLK at 64 x fs, and it has been listened to. 16 halves both BCLK and the buffer
 * memory and is what most published RP2040 I2S code uses; it is a knob rather than the
 * default because nothing here has confirmed it against this amplifier, and this project
 * has a rule about reporting only what was measured.
 */
#ifndef VKVM_I2S_SLOT_BITS
#define VKVM_I2S_SLOT_BITS 32
#endif
#if VKVM_I2S_SLOT_BITS != 16 && VKVM_I2S_SLOT_BITS != 32
#error "VKVM_I2S_SLOT_BITS must be 16 or 32"
#endif

/*
 * One block, in frames. Two of them, alternating.
 *
 * 256 frames is 11.6ms at 22050Hz, so the buffered depth is 23ms -- the same block size the
 * ESP32-S3 uses, which is worth more than tuning it: when the two boards sound different,
 * the block size is not the reason.
 *
 * IT IS ALSO THE MARGIN AGAINST A FLASH ERASE. Writing RMS parks this core (see the
 * lockout in lfs_flash.c) and a sector erase can take tens of milliseconds on some parts,
 * which is longer than this. A save may therefore be audible as a gap. Raising this trades
 * SRAM -- the one thing this board has least of -- for that gap, and 43KB is the whole
 * budget the audio stack is being fitted into.
 */
#ifndef VKVM_I2S_BLOCK_FRAMES
#define VKVM_I2S_BLOCK_FRAMES 256
#endif

#if VKVM_I2S_SLOT_BITS == 32
#define WORDS_PER_FRAME 2           /* one FIFO word per slot, sample in the top half */
#else
#define WORDS_PER_FRAME 1           /* one FIFO word per frame, both slots packed */
#endif
#define BLOCK_WORDS (VKVM_I2S_BLOCK_FRAMES * WORDS_PER_FRAME)

static uint32_t blocks[2][BLOCK_WORDS];

static PIO      pio;
static uint     sm;
static int      dma[2] = { -1, -1 };
static int      running;

static vkvm_audio_fill_fn  fill_fn;
static void               *fill_user;

static unsigned long long  frames_out;
static unsigned long long  underruns;

/*
 * What the samples actually look like, since the ear cannot tell three failures apart.
 *
 * "It sounds like white noise" has at least three causes -- the amplifier hissing with
 * nothing on the wire, the synthesiser producing garbage, and the DMA repeating a stale
 * buffer -- and they are indistinguishable from the far side of a serial cable. These
 * separate them: the largest magnitude since the last report and how many samples were not
 * zero. Kept identical to the ESP32-S3's so the two ports' reports can be compared.
 */
static int                 blk_peak;
static unsigned long long  blk_abs;       /* sum of |sample|: music is far below full scale on average */
/* How long the source takes to fill a block, against the block's own duration. A source that
 * is sometimes slower than the block is the one thing that produces underruns while the
 * stream looks healthy, and the counters above cannot tell it from a late job. */
static unsigned long long  fill_us_sum, fill_blocks, fill_over;
static unsigned            fill_us_max;
/* fill time in quarters of the block: <25 %, <50 %, <75 %, <100 %, and over */
static unsigned long long  fill_hist[5];
static unsigned long       blk_nonzero;
static unsigned long       blk_total;

/* Which block the DMA is on, as last observed, and when that was noticed. */
static int                 playing;
static uint64_t            switched_us;
static unsigned            block_us;

/* ------------------------------------------------------------------- the refill */

/*
 * An output level below unity, for an amplifier that is louder than the room wants. The
 * GAIN pin of a MAX98357A moves it in 3 dB steps; this is the fine control, applied to the
 * samples as they leave. 100 is unity. Set with -DVKVM_AUDIO_LEVEL_PERCENT=50 for -6 dB.
 */
#ifndef VKVM_AUDIO_LEVEL_PERCENT
#define VKVM_AUDIO_LEVEL_PERCENT 100
#endif
#define VKVM_AUDIO_LEVEL_Q8 (VKVM_AUDIO_LEVEL_PERCENT * 256 / 100)

static void refill(int which) {
    short  mono[VKVM_I2S_BLOCK_FRAMES];
    size_t got = 0;
    size_t i;

    if (fill_fn != NULL) {
        uint64_t t0 = time_us_64();
        unsigned dt;

        got = fill_fn(mono, VKVM_I2S_BLOCK_FRAMES, fill_user);
        dt = (unsigned) (time_us_64() - t0);
        fill_us_sum += dt;
        fill_blocks++;
        if (dt > fill_us_max)  { fill_us_max = dt; }
        if (dt > block_us)     { fill_over++; }
        fill_hist[dt >= block_us ? 4 : (dt * 4) / block_us]++;
    }
    /*
     * A short fill is silence, not a stall.
     *
     * The source may produce less than asked -- a player between clips does exactly that --
     * so the rest is zeroed and the shortfall counted. Sending fewer frames instead would
     * make the stream wait, which is the one thing that turns a quiet moment into a click.
     */
    if (got < VKVM_I2S_BLOCK_FRAMES) {
        memset(mono + got, 0, (VKVM_I2S_BLOCK_FRAMES - got) * sizeof(mono[0]));
        if (fill_fn != NULL) {
            underruns++;
        }
    }

    for (i = 0; i < VKVM_I2S_BLOCK_FRAMES; i++) {
#if VKVM_AUDIO_LEVEL_PERCENT != 100
        mono[i] = (short) ((mono[i] * VKVM_AUDIO_LEVEL_Q8) >> 8);
#endif
        int      v = mono[i];
        uint32_t s = (uint32_t) (uint16_t) mono[i];

        if (v != 0) {
            blk_nonzero++;
            if (v < 0)        { v = -v; }
            blk_abs += (unsigned) v;
            if (v > blk_peak) { blk_peak = v; }
        }
#if VKVM_I2S_SLOT_BITS == 32
        /* Left-aligned in a 32-bit slot: the sample, then sixteen zeros of padding. The
         * same value twice, because the amplifier picks its channel from the SD divider
         * and there is no reason to make callers above this think about that. */
        blocks[which][i * 2]     = s << 16;
        blocks[which][i * 2 + 1] = s << 16;
#else
        blocks[which][i] = (s << 16) | s;
#endif
    }
    blk_total += VKVM_I2S_BLOCK_FRAMES;
}

/*
 * The pump, as a core-1 job. Nothing here blocks and nothing here allocates.
 *
 * The two DMA channels chain to each other, so exactly one is busy at any moment and the
 * stream continues whether or not this runs on time. What this does is notice that a block
 * has finished, refill it, and point its channel back at the start -- chaining re-triggers
 * a channel but does not reload its read address, which is the one thing that has to happen
 * in software.
 *
 * BEING LATE IS COUNTED RATHER THAN INFERRED. If this is so late that a whole switch was
 * missed, the DMA replays a stale block: audible once, gone, and impossible to argue about
 * afterwards. The elapsed-time check below turns that into a number.
 */
static void pump(void *user) {
    int      now;
    uint64_t t;

    (void) user;
    if (!running) {
        return;
    }
    now = dma_channel_is_busy((uint) dma[0]) ? 0 : 1;
    t   = time_us_64();

    if (now != playing) {
        int done = playing;

        playing     = now;
        switched_us = t;
        /* Counted here rather than in refill(): the contract's word is "handed to the
         * hardware", and this is the point at which a block demonstrably has been. */
        frames_out += VKVM_I2S_BLOCK_FRAMES;
        refill(done);
        dma_channel_set_read_addr((uint) dma[done], blocks[done], false);
        /*
         * If the DMA moved on WHILE the block was being filled, what is playing now is
         * half old and half new. That is the definition of being too slow, and it is the
         * same counter as a short fill because it has the same cause.
         */
        if ((dma_channel_is_busy((uint) dma[0]) ? 0 : 1) != now) {
            underruns++;
        }
    } else if (t - switched_us > (uint64_t) block_us + block_us / 2) {
        /*
         * No switch seen for longer than a block and a half. Either both channels went by
         * unobserved -- a stale block has been replayed -- or the stream has stopped. Count
         * it, refill the one that is not playing, and carry on; the alternative is a stream
         * that never recovers because nothing ever looks idle again.
         */
        int other = now ^ 1;

        underruns++;
        switched_us = t;
        refill(other);
        dma_channel_set_read_addr((uint) dma[other], blocks[other], false);
    }
}

/* ------------------------------------------------------------------- open / close */

int vkvm_audio_open(int rate_hz, int channels, int buffer_ms) {
    uint offset;
    uint gpio_lo, gpio_hi;

    (void) channels;        /* the fill produces mono; both slots get it. See refill(). */
    (void) buffer_ms;       /* the depth here is two blocks; see VKVM_I2S_BLOCK_FRAMES */

    if (running) {
        return 0;
    }
    block_us = (unsigned) ((uint64_t) VKVM_I2S_BLOCK_FRAMES * 1000000u / (unsigned) rate_hz);

    gpio_lo = VKVM_PIN_I2S_DIN < VKVM_PIN_I2S_BCLK ? VKVM_PIN_I2S_DIN : VKVM_PIN_I2S_BCLK;
    gpio_hi = VKVM_PIN_I2S_DIN > VKVM_PIN_I2S_LRC  ? VKVM_PIN_I2S_DIN : VKVM_PIN_I2S_LRC;

    if (!pio_claim_free_sm_and_add_program_for_gpio_range(&i2s_out_program, &pio, &sm,
                                                          &offset, gpio_lo,
                                                          gpio_hi - gpio_lo + 1, true)) {
        vkvm_log_printf("[vkvm] audio: no PIO state machine free for I2S\n");
        return -1;
    }
    i2s_out_program_init(pio, sm, offset, VKVM_PIN_I2S_DIN, VKVM_PIN_I2S_BCLK,
                         VKVM_I2S_SLOT_BITS, (uint) rate_hz);

    dma[0] = dma_claim_unused_channel(false);
    dma[1] = dma_claim_unused_channel(false);
    if (dma[0] < 0 || dma[1] < 0) {
        vkvm_log_printf("[vkvm] audio: no DMA channels free for I2S\n");
        if (dma[0] >= 0) { dma_channel_unclaim((uint) dma[0]); dma[0] = -1; }
        if (dma[1] >= 0) { dma_channel_unclaim((uint) dma[1]); dma[1] = -1; }
        pio_sm_unclaim(pio, sm);
        return -1;
    }

    /*
     * THE REFILL HAS TO BE REGISTERED BEFORE CORE 1 STARTS. The job table is fixed once the
     * core is running so that the loop needs no lock, so the caller's order -- open the
     * audio, then vkvm_core1_start() -- is load-bearing. Failing here rather than running
     * with an unfed DMA: an unfed DMA replays the same 256 frames for ever, which is a
     * loud, continuous noise rather than a silence anybody would read as "no audio".
     *
     * The period is a quarter of a block. It only has to be short enough that a switch is
     * noticed well before the next one, and run_due() is a clock read when nothing is due.
     */
    if (vkvm_core1_add(pump, NULL, block_us / 4, "audio") != 0) {
        vkvm_log_printf("[vkvm] audio: no room for the refill job; staying silent\n");
        dma_channel_unclaim((uint) dma[0]);
        dma_channel_unclaim((uint) dma[1]);
        dma[0] = dma[1] = -1;
        pio_sm_unclaim(pio, sm);
        return -1;
    }

    /* Silence in both blocks before anything is triggered, so the first thing on the wire
     * is not whatever the SRAM held at reset. */
    memset(blocks, 0, sizeof(blocks));

    {
        int i;

        for (i = 0; i < 2; i++) {
            dma_channel_config c = dma_channel_get_default_config((uint) dma[i]);

            channel_config_set_transfer_data_size(&c, DMA_SIZE_32);
            channel_config_set_read_increment(&c, true);
            channel_config_set_write_increment(&c, false);
            channel_config_set_dreq(&c, pio_get_dreq(pio, sm, true));
            /*
             * Each channel re-triggers the other as it finishes. This is what makes the
             * stream gapless without an interrupt: the handover is in hardware, and
             * software only has to reload the address of the block that just ended, with a
             * whole block's time to do it in.
             */
            channel_config_set_chain_to(&c, (uint) dma[i ^ 1]);
            dma_channel_configure((uint) dma[i], &c, &pio->txf[sm], blocks[i],
                                  BLOCK_WORDS, false);
        }
    }

    running     = 1;
    playing     = 0;
    switched_us = time_us_64();
    pio_sm_set_enabled(pio, sm, true);
    dma_channel_start((uint) dma[0]);

    vkvm_log_printf("[vkvm] audio: I2S %d Hz, %d-bit slots (BCLK %u kHz), "
                    "BCLK %d / LRC %d / DIN %d, 2 x %d frames\n",
                    rate_hz, VKVM_I2S_SLOT_BITS,
                    (unsigned) (rate_hz * 2 * VKVM_I2S_SLOT_BITS / 1000),
                    VKVM_PIN_I2S_BCLK, VKVM_PIN_I2S_LRC, VKVM_PIN_I2S_DIN,
                    VKVM_I2S_BLOCK_FRAMES);
    return 0;
}

/*
 * Break a channel's chain by pointing it at ITSELF, which is how this hardware spells "no
 * chain" -- there is no disable bit. Clearing the field to zero would mean "chain to
 * channel 0", so stopping the pair that way restarts it instead, which is a fine way to
 * produce a stream nobody asked for and cannot stop.
 *
 * al1_ctrl is the alias that does not trigger the channel when written.
 */
static void unchain(uint ch) {
    hw_write_masked(&dma_channel_hw_addr(ch)->al1_ctrl,
                    ch << DMA_CH0_CTRL_TRIG_CHAIN_TO_LSB,
                    DMA_CH0_CTRL_TRIG_CHAIN_TO_BITS);
}

void vkvm_audio_close(void) {
    if (!running) {
        return;
    }
    running = 0;
    unchain((uint) dma[0]);
    unchain((uint) dma[1]);
    dma_channel_abort((uint) dma[0]);
    dma_channel_abort((uint) dma[1]);
    pio_sm_set_enabled(pio, sm, false);
}

void vkvm_audio_set_source(vkvm_audio_fill_fn fill, void *user) {
    fill_user = user;
    fill_fn   = fill;       /* last, so the pump never sees a new fn with an old user */
}

void vkvm_audio_stats(unsigned long long *out_frames, unsigned long long *out_underruns) {
    if (out_frames    != NULL) { *out_frames    = frames_out; }
    if (out_underruns != NULL) { *out_underruns = underruns; }
}

/*
 * Say whether samples are actually leaving, and what they look like.
 *
 * The line printed at startup says the driver opened. It says nothing about whether
 * anything is being pushed, and a silent amplifier looks identical either way -- which is
 * where the ESP32-S3 port sat for three days with correct-looking logs and no sound.
 */
void vkvm_audio_report(void) {
    unsigned long long f = frames_out, u = underruns;
    int                peak = blk_peak;
    unsigned long      nz = blk_nonzero, tot = blk_total;
    unsigned long long ab;
    const char        *verdict;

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
    if (fill_blocks > 0) {
        vkvm_log_printf("[vkvm] audio: fill %llu blocks, mean %u us, max %u us, "
                        "%llu longer than the %u us block\n",
                        fill_blocks, (unsigned) (fill_us_sum / fill_blocks), fill_us_max,
                        fill_over, block_us);
        vkvm_log_printf("[vkvm] audio: fill time by quarter of the block: <25%% %llu, <50%% %llu, "
                        "<75%% %llu, <100%% %llu, over %llu\n",
                        fill_hist[0], fill_hist[1], fill_hist[2], fill_hist[3], fill_hist[4]);
        fill_us_sum = 0; fill_blocks = 0; fill_over = 0; fill_us_max = 0;
        memset(fill_hist, 0, sizeof fill_hist);
    }
}

#else  /* VKVM_HAS_AUDIO == 0 */

/*
 * A board with no amplifier still links and still runs.
 *
 * Rule 6 in docs/AUDIO.md: not having the hardware must not be a build error or a startup
 * failure. open() reports that there is nothing, and everything above this layer carries on
 * -- which is what it already does, since there has never been any audio at all.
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
