/*
 * A GPIO key, as ESP-IDF sees one. Everything else is targets/common/keys_gpio.c.
 *
 * One struct to set a pin up and one call to read it. That this is the whole per-machine
 * part of a key driver is the reason the rest was worth sharing: the two copies that used
 * to exist differed by exactly these lines -- and by one printf that this side did not
 * have, so key presses were logged on the RP2350 and silently not here, while
 * docs/SETUP.md told the reader to expect them on both.
 */

#include "vkvm_keys_hw.h"

#include "driver/gpio.h"

void vkvm_key_gpio_init(int pin) {
    gpio_config_t cfg = {
        .pin_bit_mask = 1ULL << pin,
        .mode         = GPIO_MODE_INPUT,
        .pull_up_en   = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type    = GPIO_INTR_DISABLE,
    };
    gpio_config(&cfg);
}

int vkvm_key_gpio_read(int pin) {
    return gpio_get_level(pin) ? 1 : 0;
}
