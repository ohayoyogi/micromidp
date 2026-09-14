/*
 * The board's one pixel, used as the only display it has.
 *
 * This is not decoration. The port's own rule, learned on a Vita and written into
 * CLAUDE.md, is that a diagnostic has to distinguish "running" from "stopped" -- and over
 * a serial line a program that has hung looks exactly like one that is quietly working. A
 * light that changes colour by stage and breathes while the VM is running answers both
 * questions from across the room, without a terminal attached at all.
 *
 * The colours are chosen so that the bad ones cannot be confused with the good ones by
 * someone who is not looking closely: red is the only failure, and it is the only colour
 * that does not move.
 */

#include "hardware/clocks.h"
#include "hardware/pio.h"
#include <stdio.h>

#include "pico/stdlib.h"

#include "ws2812.pio.h"

#include "vkvm_led.h"
#include "vkvm_pins.h"

/*
 * Which light this board has, from the board header. A WS2812 carries a colour and can
 * say which stage the boot reached; a plain LED can only blink, so on those boards the
 * stage becomes a pattern and the heartbeat carries more of the weight, not less.
 */
#define LED_PIN VKVM_PIN_LED

/* Shared by every implementation: the stage table and the heartbeat below read these.
 *
 * Brightness is held low on purpose: a WS2812 at full scale is unpleasant to look at, so
 * every colour is a fraction of 255. A plain LED ignores the value and only asks whether
 * it is non-zero. */
#define LEVEL 40

static vkvm_led_stage_t stage = VKVM_LED_BOOT;

#if VKVM_LED_KIND == VKVM_LED_WS2812

static PIO      pio;
static uint     sm;
static int      ready;


/*
 * The byte order: RGB on this board, measured.
 *
 * WS2812 is documented as taking green first, and every driver assumes it. This board does
 * not: a boot-time test, since removed, named RED, GREEN and BLUE while the light showed
 * blue, red and green -- first byte red, second green, third blue.
 *
 * It took three attempts to establish that, and the first two failed for a reason worth
 * keeping. The test showed its three colours back to back, so a viewer had no marker for
 * where the sequence began; an answer off by one position describes a different
 * permutation entirely, and two honest reports contradicted each other. Only after each
 * colour was made to begin from darkness did the same answer come back twice. Anyone
 * restoring such a test for another board should start it from darkness for that reason.
 *
 * Getting this wrong does not fail. It produces a status light that says the opposite of
 * what happened -- which surfaced as a blinking red during a healthy run, a combination
 * the design forbids because the failure colour is the one that never blinks. A light that
 * had merely been the wrong shade would have gone unnoticed indefinitely.
 */
#if defined(VKVM_LED_GRB)
#define LED_BYTE_1(r, g, b) (g)         /* a standard WS2812 */
#define LED_BYTE_2(r, g, b) (r)
#define LED_BYTE_3(r, g, b) (b)
#elif defined(VKVM_LED_GBR)
#define LED_BYTE_1(r, g, b) (g)
#define LED_BYTE_2(r, g, b) (b)
#define LED_BYTE_3(r, g, b) (r)
#else   /* RGB: what this board actually does */
#define LED_BYTE_1(r, g, b) (r)
#define LED_BYTE_2(r, g, b) (g)
#define LED_BYTE_3(r, g, b) (b)
#endif

static void put(uint8_t r, uint8_t g, uint8_t b) {
    if (!ready) {
        return;
    }
    pio_sm_put_blocking(pio, sm,
                        ((uint32_t) LED_BYTE_1(r, g, b) << 24) |
                        ((uint32_t) LED_BYTE_2(r, g, b) << 16) |
                        ((uint32_t) LED_BYTE_3(r, g, b) << 8));
}

void vkvm_led_init(void) {
    uint offset;

    if (!pio_claim_free_sm_and_add_program_for_gpio_range(&ws2812_program, &pio, &sm,
                                                          &offset, LED_PIN, 1, true)) {
        return;                 /* no PIO free: the light is not worth failing the boot */
    }
    ws2812_program_init(pio, sm, offset, LED_PIN, 800000, false);
    ready = 1;
    vkvm_led_set_stage(VKVM_LED_BOOT);
}

#elif VKVM_LED_KIND == VKVM_LED_GPIO

/*
 * One pin, on or off.
 *
 * Colour is thrown away, so the stages collapse: any lit colour means "running", and the
 * only thing still distinguishable is whether the light moves. That is deliberately the
 * property this project cares most about -- a still picture cannot tell "working" from
 * "hung" -- so what survives the reduction is the part worth keeping.
 */
static int ready;

static void put(uint8_t r, uint8_t g, uint8_t b) {
    if (ready) {
        gpio_put(LED_PIN, (r | g | b) ? 1 : 0);
    }
}

void vkvm_led_init(void) {
    gpio_init(LED_PIN);
    gpio_set_dir(LED_PIN, GPIO_OUT);
    ready = 1;
    vkvm_led_set_stage(VKVM_LED_BOOT);
}

#else   /* VKVM_LED_NONE */

static void put(uint8_t r, uint8_t g, uint8_t b) {
    (void) r; (void) g; (void) b;
}

void vkvm_led_init(void) {
}

#endif

void vkvm_led_set_stage(vkvm_led_stage_t s) {
    stage = s;
    switch (s) {
    case VKVM_LED_BOOT:      put(0, 0, LEVEL);          break;  /* blue   */
    case VKVM_LED_FS:        put(0, LEVEL, LEVEL);      break;  /* cyan   */
    case VKVM_LED_INSTALL:   put(LEVEL, LEVEL, 0);      break;  /* yellow */
    case VKVM_LED_RUNNING:   put(0, LEVEL, 0);          break;  /* green  */
    case VKVM_LED_DONE:      put(LEVEL / 2, 0, LEVEL);  break;  /* violet */
    case VKVM_LED_FAILED:    put(LEVEL, 0, 0);          break;  /* red    */
    }
}

void vkvm_led_beat(void) {
    /*
     * A triangle, not a blink.
     *
     * A blink is indistinguishable from a board that is resetting in a loop. A slow rise
     * and fall is not: it can only be produced by something that keeps being called, which
     * is exactly the question being asked.
     */
    static unsigned phase;
    unsigned        level;

    if (stage == VKVM_LED_FAILED) {
        return;                 /* the one state that must not look alive */
    }
    phase = (phase + 1) & 0x7F;
    level = (phase < 64) ? phase : (128 - phase);
    level = level * LEVEL / 64;

    switch (stage) {
    case VKVM_LED_INSTALL: put((uint8_t) level, (uint8_t) level, 0); break;
    case VKVM_LED_RUNNING: put(0, (uint8_t) level, 0);               break;
    default:                                                         break;
    }
}
