/*
 * The two things a target has to say about a GPIO key, and nothing else.
 *
 * Everything above the pin -- which key is on which pin, the debounce, the log line, the
 * check that the application manager has its soft keys -- is in targets/common/keys_gpio.c
 * and is the same on every machine. This header is the seam, and it is deliberately the
 * same shape as vkvm_keypad.h's I2C seam: the Pico SDK and ESP-IDF disagree about
 * everything except which way a pull-up reads.
 *
 * WHY IT IS SPLIT AT ALL. The two targets each had their own copy of the whole driver.
 * They were identical apart from four lines of SDK call -- and not quite identical, which
 * is the point: only one of them logged key presses, docs/SETUP.md described the one that
 * did, and the other had been wrong in the documentation for as long as it existed.
 * Nothing could have noticed that, because there was nothing to compare.
 *
 * These are NOT weak. The declaration is a promise the target keeps, so a target that
 * forgets fails to link rather than linking against a stub that does nothing -- which is
 * the shape the keypad's I2C seam took, and it cost a silent afternoon.
 */

#ifndef VKVM_KEYS_HW_H
#define VKVM_KEYS_HW_H

/** Configure one pin as an input with its pull-up enabled. */
void vkvm_key_gpio_init(int pin);

/** The raw level: non-zero for high. The switch is to ground, so high means released --
 *  the inversion is in keys_gpio.c so that both machines cannot disagree about it. */
int vkvm_key_gpio_read(int pin);

#endif /* VKVM_KEYS_HW_H */
