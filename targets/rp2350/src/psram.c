/*
 * PSRAM on the RP2350's second chip select.
 *
 * The Pico SDK knows this memory exists -- xip_cache.h talks about it and one board header
 * names a chip select -- and ships nothing that brings it up. The QMI's second window has
 * to be told what is on it, and the part has to be reset and put into QPI mode before it
 * answers at all. That is what this file does.
 *
 * WHY IT IS WANTED, IN ONE NUMBER
 *
 * docs/MEMORY.md's measured heap floors: twelve MIDlets run in 192KB, and the heaviest
 * measured needs 384KB with a 416KB pool. The RP2350 is configured for 256/288, because
 * 520KB of SRAM has to hold the framebuffer and the VM's own state as well. So there are
 * MIDlets that run on the ESP32-S3 and not here, and 8MB would end that.
 *
 * EVERYTHING HERE RUNS FROM SRAM, AND THAT IS NOT OPTIONAL
 *
 * Reconfiguring the QMI means taking it out of the mode that serves execute-in-place. A
 * function doing that from flash dies on its own next instruction. Hence
 * __no_inline_not_in_flash_func on everything below and interrupts off across it: an
 * interrupt handler resident in flash would be just as fatal.
 *
 * This is the same hazard docs/AUDIO.md records as rule 5 for the audio core, arrived at
 * from the opposite direction.
 *
 * WHAT THIS FILE DOES NOT DO
 *
 * It does not move the Java heap. Bringing the memory up and using it are separate steps
 * on purpose: this one is verifiable on its own -- write a pattern, read it back, no
 * display and no VM involved -- and the question of whether the VM should live there is a
 * measurement, not a decision. See docs/STATUS.md.
 *
 * The command sequence follows the RP2350 datasheet's QMI chapter and the APS6404
 * datasheet. It is not novel; several implementations of it exist and agree.
 */

#include <stdio.h>
#include <string.h>

#include "pico/stdlib.h"
#include "hardware/clocks.h"
#include "hardware/structs/qmi.h"
#include "hardware/structs/xip_ctrl.h"
#include "hardware/sync.h"
#include "hardware/gpio.h"

#include "vkvm_pins.h"
#include "vkvm_psram.h"

#if VKVM_HAS_PSRAM

#ifndef VKVM_PIN_PSRAM_CS
#error "VKVM_HAS_PSRAM is 1 but the board header does not say which pin is the chip select"
#endif

/* GPIO19's XIP_SS_N_1 function, from io_bank0.h. The SDK has no enum for it. */
#define GPIO_FUNC_XIP_CS1 9u

/* Where the QMI maps its second window. */
#define PSRAM_BASE 0x11000000u

/* APS6404 and compatibles. KGD is the "known good die" marker returned by 0x9F. */
#define PSRAM_KGD  0x5Du

#define CMD_QPI_EXIT   0xF5u
#define CMD_READ_ID    0x9Fu
#define CMD_RSTEN      0x66u
#define CMD_RST        0x99u
#define CMD_QPI_ENTER  0x35u

static size_t  psram_bytes;
static uint8_t psram_mfid, psram_kgd, psram_eid;

/* One byte out, chip select of its own. Waits for the byte to LEAVE before releasing the
 * chip select -- the omission that made the first version send truncated commands. */
static void __no_inline_not_in_flash_func(spi_cmd)(uint32_t byte, int quad) {
    uint32_t w = byte;

    if (quad) {
        w |= QMI_DIRECT_TX_OE_BITS |
             (QMI_DIRECT_TX_IWIDTH_VALUE_Q << QMI_DIRECT_TX_IWIDTH_LSB);
    }
    qmi_hw->direct_csr |= QMI_DIRECT_CSR_ASSERT_CS1N_BITS;
    qmi_hw->direct_tx = w;
    while ((qmi_hw->direct_csr & QMI_DIRECT_CSR_TXEMPTY_BITS) == 0) {
    }
    while (qmi_hw->direct_csr & QMI_DIRECT_CSR_BUSY_BITS) {
    }
    qmi_hw->direct_csr &= ~QMI_DIRECT_CSR_ASSERT_CS1N_BITS;
    (void) qmi_hw->direct_rx;
}

static void __no_inline_not_in_flash_func(spin)(int n) {
    int i;

    for (i = 0; i < n; i++) {
        __asm volatile ("nop");
    }
}

/*
 * Reset, then into QPI.
 *
 * This is the sequence the RP2350 datasheet gives and that every working implementation
 * uses, including the one Spotpear ships for this very board in its Linux bootloader
 * (pi-pico2-linux, package/pico2-bootloader). An earlier version of this file tried four
 * variations of it, on the theory that the part was refusing to change mode.
 *
 * It was not, and this is measured rather than inferred. A probe that wrote a word with
 * 0x38 and read it back with 0xEB, by hand in direct mode, round-tripped 0xA9AAABAC on the
 * FIRST variant -- 0x35 with no reset at all. So the part was in QPI, the protocol was
 * right, and the direct-mode timing was right, while the memory window still failed at
 * every divisor. That combination leaves the window's own configuration as the only
 * candidate, which is where XIP_CTRL_WRITABLE_M1 lives.
 *
 * Two routes to the same answer, from opposite ends: reading the vendor's working code,
 * and a probe that narrowed it to one place.
 *
 * The variations are gone rather than kept, because a sweep whose premise was wrong is not
 * evidence about anything.
 */
static void __no_inline_not_in_flash_func(psram_enter_qpi)(void) {
    int i;

    qmi_hw->direct_csr = (30u << QMI_DIRECT_CSR_CLKDIV_LSB) | QMI_DIRECT_CSR_EN_BITS;
    while (qmi_hw->direct_csr & QMI_DIRECT_CSR_BUSY_BITS) {
    }
    for (i = 0; i < 3; i++) {
        uint32_t cmd = (i == 0) ? CMD_RSTEN : ((i == 1) ? CMD_RST : CMD_QPI_ENTER);

        spi_cmd(cmd, 0);
        spin(2000);
    }
    qmi_hw->direct_csr &= ~QMI_DIRECT_CSR_EN_BITS;
}

static size_t __no_inline_not_in_flash_func(psram_bringup)(void) {
    uint32_t saved;
    uint8_t  mfid = 0, kgd = 0, eid = 0;
    size_t   size;
    int      i;

    gpio_set_function(VKVM_PIN_PSRAM_CS, GPIO_FUNC_XIP_CS1);

    saved = save_and_disable_interrupts();

    /* Direct mode: the QMI stops serving XIP on this window and takes bytes from us. */
    qmi_hw->direct_csr = (10u << QMI_DIRECT_CSR_CLKDIV_LSB) | QMI_DIRECT_CSR_EN_BITS;
    while (qmi_hw->direct_csr & QMI_DIRECT_CSR_BUSY_BITS) {
    }

    /*
     * Leave QPI first, in case something already put it there -- a warm reset reruns this
     * with the part in a mode where a single-lane 0x9F means nothing. Sent as quad,
     * because that is the mode it would be in.
     */
    qmi_hw->direct_csr |= QMI_DIRECT_CSR_ASSERT_CS1N_BITS;
    qmi_hw->direct_tx = QMI_DIRECT_TX_OE_BITS |
                        (QMI_DIRECT_TX_IWIDTH_VALUE_Q << QMI_DIRECT_TX_IWIDTH_LSB) |
                        CMD_QPI_EXIT;
    while (qmi_hw->direct_csr & QMI_DIRECT_CSR_BUSY_BITS) {
    }
    (void) qmi_hw->direct_rx;
    qmi_hw->direct_csr &= ~QMI_DIRECT_CSR_ASSERT_CS1N_BITS;

    /* Read ID: command, three address bytes, then MFID, KGD, EID. */
    qmi_hw->direct_csr |= QMI_DIRECT_CSR_ASSERT_CS1N_BITS;
    for (i = 0; i < 7; i++) {
        qmi_hw->direct_tx = (i == 0) ? CMD_READ_ID : 0xFFu;
        while ((qmi_hw->direct_csr & QMI_DIRECT_CSR_TXEMPTY_BITS) == 0) {
        }
        while (qmi_hw->direct_csr & QMI_DIRECT_CSR_BUSY_BITS) {
        }
        if (i == 4) {
            mfid = (uint8_t) qmi_hw->direct_rx;
        } else if (i == 5) {
            kgd = (uint8_t) qmi_hw->direct_rx;
        } else if (i == 6) {
            eid = (uint8_t) qmi_hw->direct_rx;
        } else {
            (void) qmi_hw->direct_rx;
        }
    }
    qmi_hw->direct_csr &= ~(QMI_DIRECT_CSR_ASSERT_CS1N_BITS | QMI_DIRECT_CSR_EN_BITS);

    psram_mfid = mfid;
    psram_kgd  = kgd;
    psram_eid  = eid;
    if (kgd != PSRAM_KGD) {
        restore_interrupts(saved);
        return 0;               /* nothing there, or not a part this understands */
    }

    /* Reset, then into QPI -- see psram_enter_qpi(). */
    psram_enter_qpi();

    /* Density from the EID's top three bits. 8MB is the part on the boards here. */
    size = 1024u * 1024u;
    if (eid == 0x26u || (eid >> 5) == 2u) {
        size *= 8u;
    } else if ((eid >> 5) == 0u) {
        size *= 2u;
    } else if ((eid >> 5) == 1u) {
        size *= 4u;
    }

    restore_interrupts(saved);
    return size;
}

/*
 * Timing, applied separately so it can be applied again with different numbers.
 *
 * MAX_SELECT is the one that is not a performance knob: this part refreshes itself and
 * cannot be held selected indefinitely, so a chip select longer than about 8us loses data.
 * Silently -- the reads still return something.
 *
 * RXDELAY and the divisor are the two that cannot be reasoned out from a datasheet,
 * because they are about this board's traces. So they are not guessed here; psram_tune()
 * tries them and reports what worked.
 */
static void __no_inline_not_in_flash_func(psram_timing)(uint32_t divisor,
                                                        uint32_t rxdelay) {
    uint32_t saved = save_and_disable_interrupts();
    {
        uint32_t clock_hz  = clock_get_hz(clk_sys);
        uint32_t period_fs = (uint32_t) (1000000000000000ull / clock_hz);
        uint32_t max_sel   = (125u * 1000000u) / period_fs;
        uint32_t min_desel = (18u * 1000000u + (period_fs - 1u)) / period_fs - divisor;

        /*
         * WRITES TO THIS WINDOW ARE OFF UNTIL THIS BIT IS SET, AND THAT WAS THE WHOLE BUG.
         *
         * XIP_CTRL_WRITABLE_M1 resets to 0, and the datasheet is explicit about what that
         * means: "the read-only behaviour is implemented by downgrading writes to reads,
         * so writes will still cause allocation of an address, but have no other effect".
         *
         * No fault, no error bit -- the store simply evaporates and the load afterwards
         * returns whatever the uninitialised part held. Which is exactly what was seen:
         * wrote 0, read 0x16186c79. Everything downstream then looked like a memory that
         * answers and does not remember, so three separate theories were pursued -- the
         * timing, the QPI entry, the protocol -- and all three were sound, and none of
         * them was it.
         */
        xip_ctrl_hw->ctrl |= XIP_CTRL_WRITABLE_M1_BITS;

        qmi_hw->m[1].timing =
            /* The part pages every 1024 bytes and a burst may not cross one. */
            (QMI_M1_TIMING_PAGEBREAK_VALUE_1024 << QMI_M1_TIMING_PAGEBREAK_LSB) |
            (3u        << QMI_M1_TIMING_SELECT_HOLD_LSB)  |
            (1u        << QMI_M1_TIMING_COOLDOWN_LSB)     |
            (rxdelay   << QMI_M1_TIMING_RXDELAY_LSB)      |
            (max_sel   << QMI_M1_TIMING_MAX_SELECT_LSB)   |
            (min_desel << QMI_M1_TIMING_MIN_DESELECT_LSB) |
            (divisor   << QMI_M1_TIMING_CLKDIV_LSB);

        /* Quad read (0xEB) and quad write (0x38), everything on four lanes. */
        qmi_hw->m[1].rfmt =
            (QMI_M1_RFMT_PREFIX_WIDTH_VALUE_Q << QMI_M1_RFMT_PREFIX_WIDTH_LSB) |
            (QMI_M1_RFMT_ADDR_WIDTH_VALUE_Q   << QMI_M1_RFMT_ADDR_WIDTH_LSB)   |
            (QMI_M1_RFMT_SUFFIX_WIDTH_VALUE_Q << QMI_M1_RFMT_SUFFIX_WIDTH_LSB) |
            (QMI_M1_RFMT_DUMMY_WIDTH_VALUE_Q  << QMI_M1_RFMT_DUMMY_WIDTH_LSB)  |
            (QMI_M1_RFMT_DUMMY_LEN_VALUE_24   << QMI_M1_RFMT_DUMMY_LEN_LSB)    |
            (QMI_M1_RFMT_DATA_WIDTH_VALUE_Q   << QMI_M1_RFMT_DATA_WIDTH_LSB)   |
            (QMI_M1_RFMT_PREFIX_LEN_VALUE_8   << QMI_M1_RFMT_PREFIX_LEN_LSB);
        qmi_hw->m[1].rcmd = 0xEBu;

        qmi_hw->m[1].wfmt =
            (QMI_M1_WFMT_PREFIX_WIDTH_VALUE_Q << QMI_M1_WFMT_PREFIX_WIDTH_LSB) |
            (QMI_M1_WFMT_ADDR_WIDTH_VALUE_Q   << QMI_M1_WFMT_ADDR_WIDTH_LSB)   |
            (QMI_M1_WFMT_SUFFIX_WIDTH_VALUE_Q << QMI_M1_WFMT_SUFFIX_WIDTH_LSB) |
            (QMI_M1_WFMT_DUMMY_WIDTH_VALUE_Q  << QMI_M1_WFMT_DUMMY_WIDTH_LSB)  |
            (QMI_M1_WFMT_DATA_WIDTH_VALUE_Q   << QMI_M1_WFMT_DATA_WIDTH_LSB)   |
            (QMI_M1_WFMT_PREFIX_LEN_VALUE_8   << QMI_M1_WFMT_PREFIX_LEN_LSB);
        qmi_hw->m[1].wcmd = 0x38u;
    }
    restore_interrupts(saved);
}

/*
 * Prove it, rather than report a size the chip volunteered.
 *
 * The ID says how big the part claims to be; it says nothing about whether the timing is
 * right or the wiring is good. Bad timing does not fail, it returns plausible rubbish --
 * and the failure this most needs to catch is aliasing, where a too-small part wraps and
 * every address appears to work while holding someone else's data.
 *
 * So: a pattern that depends on the address, written across the whole range at a stride
 * far larger than the 16KB cache so nothing is answered from it, then read back.
 */
static int __no_inline_not_in_flash_func(psram_verify)(size_t size, int quiet) {
    volatile uint32_t *p = (volatile uint32_t *) PSRAM_BASE;
    const size_t       stride = 64u * 1024u / sizeof(uint32_t);
    size_t             words = size / sizeof(uint32_t);
    size_t             i;

    for (i = 0; i < words; i += stride) {
        p[i] = (uint32_t) (i * 2654435761u);
    }
    for (i = 0; i < words; i += stride) {
        if (p[i] != (uint32_t) (i * 2654435761u)) {
            if (!quiet) {
                printf("[vkvm] psram: readback failed at +0x%08x "
                       "(got 0x%08x, want 0x%08x)\n",
                       (unsigned) (i * sizeof(uint32_t)), (unsigned) p[i],
                       (unsigned) (i * 2654435761u));
            }
            return 0;
        }
    }
    return 1;
}

/*
 * FIND THE TIMING RATHER THAN GUESS IT.
 *
 * The first attempt picked one divisor and one RXDELAY from what the datasheets imply, and
 * the part reported 8MB and then returned rubbish -- so the chip is there, the chip select
 * is right, single-lane SPI works, and something about the memory-mapped quad path does
 * not. The candidates are the clock divisor, the sample delay, and whether the part
 * entered QPI at all, and no amount of reading settles which: RXDELAY in particular is a
 * property of this board's traces, not of the part.
 *
 * A sweep answers it in one boot instead of one round trip per guess, and it leaves behind
 * something more useful than a working number -- the shape of the working region. A single
 * passing combination surrounded by failures is a board running at its margin; a block of
 * them is a board with room to spare.
 *
 * Slowest first, so the configuration chosen is the most conservative that works.
 */
static int psram_tune(size_t size) {
    /*
     * FASTEST WITH MARGIN, NOT SLOWEST THAT WORKS.
     *
     * The first version tried slowest first and took the first pass, which on this board
     * chose /4 -- 37MHz -- while /2 at 75MHz passed at two of three sample delays. That is
     * not caution, it is throwing away half the bandwidth, and it would have biased the
     * one measurement this whole exercise exists to make: whether the interpreter can live
     * with its heap out here.
     *
     * So: fastest divisor first, and within a divisor take the MIDDLE of a run of passes
     * rather than its first member. A setting that passes with failures on both sides is a
     * setting at the edge of the eye; the middle of a run is where the margin is. A run of
     * one is not used at all -- it may be luck.
     */
    /*
     * Forced by the build when VKVM_PSRAM_DIV is set, because the clock is not only a
     * speed knob: at /2 the part is running at 75MHz and drawing accordingly, and this
     * board's single step-down converter also feeds the display, its backlight and the
     * RP2350 itself. A supply that sags takes the panel out first -- backlight on, nothing
     * driven, which reads as a white screen -- and recovers only when power is removed and
     * left off, which is what thermal or current protection looks like from outside.
     */
#ifdef VKVM_PSRAM_DIV
    static const uint32_t divisors[] = { VKVM_PSRAM_DIV };
#else
    static const uint32_t divisors[] = { 2u, 3u, 4u };
#endif
    unsigned d, r;
    int      found = 0;
    uint32_t best_div = 0, best_rx = 0;

    printf("[vkvm] psram: tuning (rows = SPI divisor, columns = RXDELAY 0..3)\n");
    for (d = 0; d < sizeof(divisors) / sizeof(divisors[0]); d++) {
        int run_start = -1, run_len = 0, best_start = -1, best_len = 0;

        printf("[vkvm]   /%u:", (unsigned) divisors[d]);
        for (r = 0; r <= 3u; r++) {
            int ok;

            psram_timing(divisors[d], r);
            ok = psram_verify(size, 1);
            printf(" %s", ok ? "ok  " : "FAIL");
            if (ok) {
                if (run_start < 0) {
                    run_start = (int) r;
                    run_len   = 0;
                }
                run_len++;
                if (run_len > best_len) {
                    best_len   = run_len;
                    best_start = run_start;
                }
            } else {
                run_start = -1;
            }
        }
        printf("   (longest run %d)\n", best_len);
        if (!found && best_len >= 2) {
            found    = 1;
            best_div = divisors[d];
            best_rx  = (uint32_t) (best_start + best_len / 2);
        }
    }
    if (!found) {
        return 0;
    }
    psram_timing(best_div, best_rx);
    printf("[vkvm] psram: using divisor /%u, RXDELAY %u (%u MHz)\n",
           (unsigned) best_div, (unsigned) best_rx,
           (unsigned) (clock_get_hz(clk_sys) / best_div / 1000000u));
    return 1;
}

size_t vkvm_psram_init(void) {
    size_t size = psram_bringup();

    printf("[vkvm] psram: id mfid=0x%02x kgd=0x%02x eid=0x%02x\n",
           psram_mfid, psram_kgd, psram_eid);
    if (size == 0) {
        printf("[vkvm] psram: no usable device on GP%d (kgd should be 0x%02x)\n",
               VKVM_PIN_PSRAM_CS, PSRAM_KGD);
        return 0;
    }
    printf("[vkvm] psram: %u MB reported\n", (unsigned) (size / (1024 * 1024)));

    if (!psram_tune(size)) {
        printf("[vkvm] psram: DISABLED -- it answered its ID but no timing made the "
               "memory keep what it was given. Not used; nothing else changes.\n");
        psram_bytes = 0;
        return 0;
    }
    psram_bytes = size;
    printf("[vkvm] psram: %u MB at 0x%08x, verified\n",
           (unsigned) (size / (1024 * 1024)), (unsigned) PSRAM_BASE);
    return size;
}

size_t vkvm_psram_size(void) {
    return psram_bytes;
}

/*
 * A bump pointer, and that is the whole allocator.
 *
 * The only caller wants one block for the life of the program -- the VM commits its heap
 * up front and never gives it back -- so a free list would be code for a case that does
 * not arise. If something later needs to share this memory, that is when it earns an
 * allocator.
 */
static size_t psram_used;

void *vkvm_psram_alloc(size_t size) {
    size_t aligned = (size + 7u) & ~(size_t) 7u;
    void  *p;

    if (psram_bytes == 0 || aligned > psram_bytes - psram_used) {
        return NULL;
    }
    p = (void *) (PSRAM_BASE + psram_used);
    psram_used += aligned;
    return p;
}

void *vkvm_psram_base(void) {
    return (psram_bytes != 0) ? (void *) PSRAM_BASE : NULL;
}

#ifdef VKVM_HEAP_IN_PSRAM
/*
 * The VM's heap, out of PSRAM.
 *
 * Overrides the weak default in javacall/implementation/common/memory.c. Returning NULL
 * is not a failure here -- the caller falls back to malloc, so a board whose PSRAM did not
 * come up boots exactly as it did before, with the smaller SRAM heap.
 *
 * The framebuffer deliberately stays where it is. It is streamed to the panel in row order
 * every frame, which is close to the worst thing to put behind a 16KB cache, and the
 * question this build exists to answer is about the heap.
 */
void *vkvm_platform_heap_pool(long size) {
    /*
     * ONE RESERVATION, HANDED OUT AGAIN EACH TIME.
     *
     * The first version called vkvm_psram_alloc per request, which is a bump pointer that
     * never frees -- written for "one block for the life of the program", which is what the
     * comment on it says and is not what happens here. The VM takes a pool when it starts
     * and gives it back when it stops, and this firmware starts a VM per suite installed
     * and again per MIDlet launched. So each session consumed another megabyte and the
     * addresses walked upward, 0x11000000 then 0x11110000, which is what the log showed.
     *
     * Reserving once and returning the same block is what the usage actually is. It also
     * means a session cannot be handed less memory than the last one got.
     */
    static void *pool;
    static size_t pool_size;

    if (pool == NULL) {
        pool = vkvm_psram_alloc((size_t) size);
        pool_size = (pool != NULL) ? (size_t) size : 0;
        printf("[vkvm] psram: heap pool %ld bytes %s\n", size,
               (pool != NULL) ? "from PSRAM (reserved once)"
                              : "NOT available -- falling back to SRAM");
    } else if ((size_t) size > pool_size) {
        printf("[vkvm] psram: heap pool %ld bytes wanted, %u reserved -- using SRAM\n",
               size, (unsigned) pool_size);
        return NULL;
    }
    return pool;
}
#endif

#else   /* !VKVM_HAS_PSRAM */

size_t vkvm_psram_init(void) { return 0; }
size_t vkvm_psram_size(void) { return 0; }
void  *vkvm_psram_base(void) { return NULL; }

#endif
