/*
 * The RP2350's second QSPI chip select, if a board has memory on it.
 *
 * Three functions and no allocator: bringing the memory up and deciding what should live
 * there are separate questions, and only the first one has a right answer that does not
 * depend on a measurement. See src/psram.c.
 */

#ifndef VKVM_PSRAM_H
#define VKVM_PSRAM_H

#include <stddef.h>

/*
 * Bring it up and prove it keeps what it is given. Returns the verified size in bytes, or
 * 0 -- which is not an error on a board without the part, and is the answer callers must
 * handle either way.
 *
 * Call once, early, before anything wants the memory. Runs with interrupts off.
 */
size_t vkvm_psram_init(void);

size_t vkvm_psram_size(void);   /* 0 until init succeeds */

/* One block, never freed -- see the note in psram.c. NULL if PSRAM is not up or the
 * request does not fit. */
void *vkvm_psram_alloc(size_t size);
void  *vkvm_psram_base(void);   /* NULL until init succeeds */

#endif /* VKVM_PSRAM_H */
