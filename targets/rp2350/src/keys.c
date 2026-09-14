/*
 * A GPIO key, as the Pico SDK sees one. Everything else is targets/common/keys_gpio.c.
 *
 * Three calls to set a pin up and one to read it. That this is the whole per-machine part
 * of a key driver is the reason the rest was worth sharing: the two copies that used to
 * exist differed by exactly these lines and by one printf that only one of them had.
 */

#include "vkvm_keys_hw.h"

#include "pico/stdlib.h"

void vkvm_key_gpio_init(int pin) {
    gpio_init((uint) pin);
    gpio_set_dir((uint) pin, GPIO_IN);
    gpio_pull_up((uint) pin);
}

int vkvm_key_gpio_read(int pin) {
    return gpio_get((uint) pin) ? 1 : 0;
}
