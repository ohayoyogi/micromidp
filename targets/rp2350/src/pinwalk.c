/*
 * Drive every output this board uses, one at a time, so a meter can find the dead one.
 *
 * WHY THIS EXISTS
 *
 * A ground wire touched a pin. After that the display went white and recovered only after
 * the board had been off for a long time, which is what a damaged driver looks like when
 * it still works cold. The useful question stopped being "which of our changes did this"
 * and became "which pin no longer drives", and nothing in the normal boot answers it: a
 * weak pin still toggles, and the display simply misbehaves somewhere downstream.
 *
 * So: each pin is named, then held high for a second, then low for a second, then released.
 * Probe the pin with a meter against ground. A healthy RP2350 output sits within a few tens
 * of millivolts of 3V3 and of 0V, and holds there. A damaged one reads somewhere in
 * between, or sags when the probe is on it, or reads correctly and cannot hold the display
 * line it is connected to.
 *
 * Nothing else runs while this does -- no VM, no panel -- because a pin that is being
 * measured must not also be carrying traffic.
 */

#include <stdio.h>

#include "pico/stdlib.h"

#include "vkvm_pins.h"
#include "vkvm_pinwalk.h"

#ifdef VKVM_PIN_WALK

typedef struct { int pin; const char *name; } walk_pin;

static const walk_pin pins[] = {
    { VKVM_PIN_LCD_SCK,  "LCD SCK"  },
    { VKVM_PIN_LCD_MOSI, "LCD MOSI" },
    { VKVM_PIN_LCD_DC,   "LCD DC"   },
    { VKVM_PIN_LCD_CS,   "LCD CS"   },
    { VKVM_PIN_LCD_RST,  "LCD RST"  },
#if VKVM_BL_LEVEL >= 0
    { VKVM_PIN_LCD_BL,   "LCD BL"   },
#endif
};

void vkvm_pinwalk(void) {
    unsigned i;

    printf("\n[vkvm] PIN WALK -- nothing else is running.\n");
    printf("[vkvm] Probe each pin against GND. Healthy: near 3V3 then near 0V, steady.\n\n");

    for (;;) {
        for (i = 0; i < sizeof(pins) / sizeof(pins[0]); i++) {
            gpio_init(pins[i].pin);
            gpio_set_dir(pins[i].pin, GPIO_OUT);

            printf("[vkvm]   GP%-2d %-9s HIGH\n", pins[i].pin, pins[i].name);
            gpio_put(pins[i].pin, 1);
            sleep_ms(1000);

            printf("[vkvm]   GP%-2d %-9s low\n", pins[i].pin, pins[i].name);
            gpio_put(pins[i].pin, 0);
            sleep_ms(1000);

            /* Released before moving on, so two pins are never driven at once and a short
             * between neighbours shows up as one pin only. */
            gpio_set_dir(pins[i].pin, GPIO_IN);
        }
        printf("[vkvm]   ---- round complete, repeating ----\n");
    }
}

#endif
