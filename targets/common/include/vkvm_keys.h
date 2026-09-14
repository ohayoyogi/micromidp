/*
 * The keys, as the application sees them.
 *
 * Which physical pins these are, and how many exist, is the board's business -- see the
 * board header each target selects. What is common is the shape: poll, debounce, deliver
 * edges. A board with soft keys wired reports seven; the RP2350 board has pins for only
 * five and reports five.
 */

#ifndef VKVM_KEYS_H
#define VKVM_KEYS_H

void vkvm_keys_init(void);

/** Call every slice. Debounces and delivers press/release edges to MIDP. */
void vkvm_keys_poll(void);

/** The key's name, for logs. Defined beside the debounce in keys_gpio.c. */
const char *vkvm_key_name(int key);

#endif /* VKVM_KEYS_H */
