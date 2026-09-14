/*
 * The board's WS2812, as a status display.
 *
 * The RP2350 version of this file with ESP-IDF's RMT in place of PIO. Both exist for the
 * same reason and generate the same waveform: WS2812 encodes a bit in the WIDTH of a
 * pulse, so a late edge is a different bit, and bit-banging it means disabling interrupts
 * for the whole word. RMT is the ESP32's answer to that, as PIO is the RP2350's.
 *
 * WHY A STATUS LIGHT AT ALL
 *
 * On a board whose screen may not be wired yet, this is the entire user interface, and it
 * exists for the rule this project keeps relearning: a still picture cannot tell "working"
 * from "hung". The colour says which stage the boot reached; the breathing says it is
 * still going.
 *
 * BYTE ORDER IS NOT ASSUMED
 *
 * WS2812 is documented as taking green first and this board is expected to do so, but the
 * RP2350 board did not -- it took red first, and establishing that took three attempts
 * because the first test showed three colours back to back with no marker for where the
 * sequence began. If the colours below come out wrong on hardware, that is this table and
 * not the stage logic; VKVM_LED_RGB selects the other order.
 */

#include <stdio.h>

#include "driver/rmt_tx.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_err.h"

#include "vkvm_led.h"
#include "vkvm_pins.h"

/*
 * Brightness is held low on purpose: a WS2812 at full scale is unpleasant to look at, so
 * every colour below is a fraction of 255.
 */
#define LEVEL 40

static vkvm_led_stage_t stage = VKVM_LED_BOOT;

#if VKVM_LED_KIND == VKVM_LED_WS2812

#if defined(VKVM_LED_RGB)
#define LED_BYTE_1(r, g, b) (r)
#define LED_BYTE_2(r, g, b) (g)
#define LED_BYTE_3(r, g, b) (b)
#else   /* GRB: what a standard WS2812 takes, and what this board is expected to be */
#define LED_BYTE_1(r, g, b) (g)
#define LED_BYTE_2(r, g, b) (r)
#define LED_BYTE_3(r, g, b) (b)
#endif

/* 10MHz tick = 100ns, which divides the WS2812's timings evenly. */
#define LED_RES_HZ 10000000

/*
 * One output per candidate pin.
 *
 * This board ships with the WS2812 on GPIO48 or on GPIO38 depending on revision -- the
 * vendor's own repository carries an issue titled "RGB LED on PIN 48 not working?" and the
 * schematic differs between versions. Nothing in software can tell which one is in front
 * of it, and a status light that is dark is indistinguishable from a board that is dead.
 *
 * So both are driven with the same data. The pin that is not the LED is one this project
 * does not otherwise use on this board, and an ESP32-S3 has four RMT transmit channels
 * against the two spent here. Once a board has been seen to light up, VKVM_PIN_LED_ALT
 * can be deleted and the survivor kept -- but until then, guessing costs a round trip and
 * this costs a spare pin.
 *
 * Each output gets its own encoders: the same encoder object carries state across a
 * transmission, so sharing one between two channels would corrupt whichever went second.
 */
typedef struct {
    int                  pin;
    rmt_channel_handle_t chan;
    rmt_encoder_handle_t enc;    /* the three colour bytes */
    rmt_encoder_handle_t reset;  /* the latch that makes them take effect */
    int                  ready;
    int                  complained;
} led_out_t;

static led_out_t outs[] = {
    { VKVM_PIN_LED, NULL, NULL, NULL, 0, 0 },
#ifdef VKVM_PIN_LED_ALT
    { VKVM_PIN_LED_ALT, NULL, NULL, NULL, 0, 0 },
#endif
};

#define NUM_OUTS (sizeof(outs) / sizeof(outs[0]))

static int ready;

/*
 * The latch.
 *
 * A WS2812 shifts the bits it is sent into a register and only moves them to the LED when
 * the line has been low for more than 50us. ESP-IDF's own led_strip encoder is a composite
 * for this reason -- bytes, then a reset code -- and the first version of this file sent
 * only the bytes. That can still work, because the line idles low between transmissions
 * and the gap is usually long enough, but it depends on when the next call happens rather
 * than on anything this code does.
 *
 * 250 + 250 ticks at 0.1us is 50us, split across the symbol's two halves because each
 * half's duration field is 15 bits.
 */
static const rmt_symbol_word_t reset_code = {
    .level0 = 0, .duration0 = 250,
    .level1 = 0, .duration1 = 250,
};

static void put(uint8_t r, uint8_t g, uint8_t b) {
    uint8_t               grb[3];
    rmt_transmit_config_t tx = { .loop_count = 0 };
    unsigned              i;

    if (!ready) {
        return;
    }
    grb[0] = LED_BYTE_1(r, g, b);
    grb[1] = LED_BYTE_2(r, g, b);
    grb[2] = LED_BYTE_3(r, g, b);

    /* One at a time, waiting between: grb is on this stack and must outlive the transfer
     * that reads it. */
    for (i = 0; i < NUM_OUTS; i++) {
        esp_err_t e1, e2, e3;

        if (!outs[i].ready) {
            continue;
        }
        e1 = rmt_transmit(outs[i].chan, outs[i].enc, grb, sizeof(grb), &tx);
        e2 = rmt_transmit(outs[i].chan, outs[i].reset, &reset_code, sizeof(reset_code), &tx);
        e3 = rmt_tx_wait_all_done(outs[i].chan, 100);

        /*
         * Once per pin, and then never again.
         *
         * These three calls had their results discarded, so a channel that refused every
         * transmission looked exactly like one that was driving an LED nobody had wired.
         * Reporting every failure would fill the log -- put() runs once per VM slice --
         * so the first is the one that matters and the rest are the same news.
         */
        if ((e1 != ESP_OK || e2 != ESP_OK || e3 != ESP_OK) && !outs[i].complained) {
            outs[i].complained = 1;
            printf("[vkvm] led: GPIO%d transmit failed (%s / %s / %s)\n", outs[i].pin,
                   esp_err_to_name(e1), esp_err_to_name(e2), esp_err_to_name(e3));
        }
    }
}

void vkvm_led_init(void) {
    unsigned i;
    int      up = 0;

    for (i = 0; i < NUM_OUTS; i++) {
        rmt_tx_channel_config_t chan_cfg = {
            .gpio_num          = outs[i].pin,
            .clk_src           = RMT_CLK_SRC_DEFAULT,
            .resolution_hz     = LED_RES_HZ,
            .mem_block_symbols = 64,
            .trans_queue_depth = 4,
        };
        /*
         * The WS2812's own timings, and the same numbers ESP-IDF's led_strip example
         * computes: a bit is a high period followed by a low one whose ratio carries the
         * value. 0 is 0.3us high / 0.9us low, 1 is 0.9us high / 0.3us low.
         */
        rmt_bytes_encoder_config_t enc_cfg = {
            .bit0 = { .level0 = 1, .duration0 = 3, .level1 = 0, .duration1 = 9 },
            .bit1 = { .level0 = 1, .duration0 = 9, .level1 = 0, .duration1 = 3 },
            .flags.msb_first = 1,
        };
        rmt_copy_encoder_config_t copy_cfg = {0};
        esp_err_t err;

        if ((err = rmt_new_tx_channel(&chan_cfg, &outs[i].chan)) != ESP_OK ||
            (err = rmt_new_bytes_encoder(&enc_cfg, &outs[i].enc)) != ESP_OK ||
            (err = rmt_new_copy_encoder(&copy_cfg, &outs[i].reset)) != ESP_OK ||
            (err = rmt_enable(outs[i].chan)) != ESP_OK) {
            /*
             * Reported, because a status light is the one component that cannot report
             * its own failure. A wrong pin or a busy RMT looks exactly like a board that
             * is dead while working perfectly -- the confusion this light exists to
             * prevent.
             */
            printf("[vkvm] led: GPIO%d unavailable (%s)\n",
                   outs[i].pin, esp_err_to_name(err));
            continue;
        }
        outs[i].ready = 1;
        up++;
    }

    if (up == 0) {
        printf("[vkvm] led: no output came up; continuing without it\n");
        return;             /* a light is not worth failing the boot over */
    }

    ready = 1;

    /*
     * Full brightness, briefly, before anything else.
     *
     * A self-test was deliberately removed from the RP2350 driver once it had answered
     * its question; this one asks a different question and will go the same way. There it
     * was "which byte comes first", already known. Here it is "does this light up at
     * all", and the running colours cannot answer it: they sit at 40 of 255, and a report
     * of "nothing visible" cannot distinguish a dead output from one that is simply too
     * dim to notice against room light.
     *
     * White, because it drives all three channels and does not depend on the byte order
     * being right. Half a second, because that is long enough to catch and short enough
     * not to matter on every boot.
     */
    put(255, 255, 255);
    vTaskDelay(pdMS_TO_TICKS(500));
    put(0, 0, 0);
    vTaskDelay(pdMS_TO_TICKS(150));

    printf("[vkvm] led: WS2812 on GPIO%d", outs[0].pin);
    for (i = 1; i < NUM_OUTS; i++) {
        printf(" and GPIO%d", outs[i].pin);
    }
    printf(", %s order, brightness %d/255%s\n",
#if defined(VKVM_LED_RGB)
           "RGB",
#else
           "GRB",
#endif
           LEVEL,
           NUM_OUTS > 1 ? " (both driven: this board ships either way)" : "");
    printf("[vkvm] led: flashed white at full brightness for 500ms just now -- "
           "if nothing was seen, the pin or the wiring is wrong, not the level\n");
    vkvm_led_set_stage(VKVM_LED_BOOT);
}

#elif VKVM_LED_KIND == VKVM_LED_RGB_GPIO

/*
 * Three GPIO through three resistors -- an ordinary RGB LED, not a WS2812.
 *
 * Driven by LEDC rather than plain on/off because the stage colours are mixtures and the
 * heartbeat is a slow rise and fall. A blink can be produced by a board resetting in a
 * loop; a triangle cannot.
 *
 * ACTIVE LOW: the common pin goes to 3V3 and each colour sinks through its resistor, so a
 * duty of zero is full brightness. That is inverted below rather than in the colour table,
 * so the stage colours stay readable.
 *
 * ALL THREE PINS ARE STRAPPING PINS, AND THAT IS NOT A MISTAKE IN THE MAP -- IT IS WHERE
 * THE BOARD PUT THE LED. What each does at reset:
 *
 *   GPIO0    boot mode. HIGH is normal, LOW is the ROM download mode. The green channel
 *            lit at the moment of a reset therefore asks for download mode. On a board
 *            with no BOOT button that is arguably a feature; it is definitely a surprise.
 *   GPIO45   VDD_SPI voltage. LOW selects 3.3V, which is what the flash here wants.
 *            LED off means this pin is HIGH, which would select 1.8V -- if the strap is
 *            still live. It is presumably not: Arduino's own Nano ESP32 drives this pin
 *            as its blue LED, which would brick the design if the VDD_SPI_FORCE eFuse
 *            were not burned. Presumably, not verified here.
 *   GPIO46   boot mode, and LOW is the normal state, which is also LED-on.
 *
 * IF THIS BOARD EVER FAILS TO COME BACK FROM A RESET, THIS FILE IS THE FIRST SUSPECT.
 * Setting VKVM_LED_KIND to VKVM_LED_NONE in the board header turns it all off.
 */

#include "driver/ledc.h"

#define LED_TIMER   LEDC_TIMER_0
#define LED_MODE    LEDC_LOW_SPEED_MODE
#define LED_RES     LEDC_TIMER_8_BIT

static const int led_pins[3] = { VKVM_PIN_LED_R, VKVM_PIN_LED_G, VKVM_PIN_LED_B };
static int ready;

static void put(uint8_t r, uint8_t g, uint8_t b) {
    const uint8_t v[3] = { r, g, b };
    unsigned i;

    if (!ready) {
        return;
    }
    for (i = 0; i < 3; i++) {
#ifdef VKVM_LED_ACTIVE_LOW
        uint32_t duty = 255u - v[i];
#else
        uint32_t duty = v[i];
#endif
        ledc_set_duty(LED_MODE, (ledc_channel_t) i, duty);
        ledc_update_duty(LED_MODE, (ledc_channel_t) i);
    }
}

void vkvm_led_init(void) {
    ledc_timer_config_t tcfg = {
        .speed_mode      = LED_MODE,
        .timer_num       = LED_TIMER,
        .duty_resolution = LED_RES,
        .freq_hz         = 5000,       /* well above anything an eye follows */
        .clk_cfg         = LEDC_AUTO_CLK,
    };
    unsigned i;

    if (ledc_timer_config(&tcfg) != ESP_OK) {
        printf("[vkvm] led: LEDC timer unavailable; continuing without it\n");
        return;
    }
    for (i = 0; i < 3; i++) {
        ledc_channel_config_t ccfg = {
            .gpio_num   = led_pins[i],
            .speed_mode = LED_MODE,
            .channel    = (ledc_channel_t) i,
            .timer_sel  = LED_TIMER,
            .duty       = 255,          /* off, for an active-low part */
            .hpoint     = 0,
        };
        if (ledc_channel_config(&ccfg) != ESP_OK) {
            printf("[vkvm] led: GPIO%d unavailable; continuing without the light\n",
                   led_pins[i]);
            return;
        }
    }
    ready = 1;
    printf("[vkvm] led: RGB on GPIO%d/%d/%d, active %s, brightness %d/255\n",
           led_pins[0], led_pins[1], led_pins[2],
#ifdef VKVM_LED_ACTIVE_LOW
           "low",
#else
           "high",
#endif
           LEVEL);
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
