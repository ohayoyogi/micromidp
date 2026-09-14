/*
 * The twelve-key pad, and the two functions a target owes it.
 *
 * The split is deliberate: everything above the wire -- registers, configuration,
 * debounce, which bit is which key -- is shared and identical on both machines, and the
 * only per-target part is how to move a byte over I2C, because the Pico SDK and ESP-IDF
 * agree about nothing else.
 *
 * A board opts in with VKVM_HAS_KEYPAD, VKVM_KEYPAD_ADDR and its I2C pins. Without them
 * this compiles to two stubs and the seven GPIO keys are all there is.
 */

#ifndef VKVM_KEYPAD_H
#define VKVM_KEYPAD_H

#include "javacall_keypress.h"

/*
 * NO BOARD HEADER HERE, AND THAT IS THE POINT.
 *
 * The first version included vkvm_pins.h to read VKVM_KEYPAD_ADDR, which put a target's
 * board file on the include path of the shared port layer -- the wrong way round, and the
 * javacall build refused it, correctly. The address comes in as an argument instead, and a
 * board with no expander simply never calls this.
 *
 * Returns 0 when the expander answered. Failure is not fatal: the board keeps its GPIO
 * keys and says so once.
 */
int  vkvm_keypad_init(int i2c_address);

/* Called from the slice loop beside vkvm_keys_poll(). */
void vkvm_keypad_poll(void);

/* ---- what the target supplies ---------------------------------------------------- */
/*
 * Weakly defined in keypad.c as "no bus", so that a target which wants none of this needs
 * to do nothing and still links.
 */

int vkvm_i2c_init(void);
int vkvm_i2c_write_reg(int addr, int reg, int value);
int vkvm_i2c_read_reg(int addr, int reg, unsigned char *out);

#endif /* VKVM_KEYPAD_H */
