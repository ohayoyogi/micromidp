/*
 * The panel, as the application sees it.
 *
 * vkvm_lcd_present matches vkvm_present_fn exactly, so it is handed straight to
 * vkvm_set_present() and MIDP's frames arrive here with nothing in between. That seam is
 * the same one the libretro core uses on a Vita; this is a different implementation of it
 * and not a different design.
 */

#ifndef VKVM_LCD_H
#define VKVM_LCD_H

#include <stdint.h>

void vkvm_lcd_init(void);

/** Fill the whole panel. RGB565. */
void vkvm_lcd_clear(uint16_t colour);

/** The frame sink. Signature is vkvm_present_fn's. */
void vkvm_lcd_present(const uint16_t *pixels, int width, int height,
                      int yStart, int yEnd, void *user);

/** How many updates have reached the panel. See the note in panel.c. */
unsigned long vkvm_lcd_frames(void);

/**
 * How long the panel has taken, and how much has gone to it.
 *
 * The question this exists for: is the display the reason a MIDlet is slow, or is the
 * interpreter? Both look the same from a frame rate. The transfer blocks the VM -- there
 * is one frame buffer and it must not be redrawn mid-transfer -- so microseconds spent
 * here are microseconds the VM did not run, and the fraction of wall time is the answer.
 *
 * Either pointer may be NULL.
 */
void vkvm_lcd_stats(unsigned long long *busy_us, unsigned long long *bytes);

/**
 * Chunks queued, refused, reaped, and frames that ran out of transaction slots.
 *
 * Reported from the slice loop, never from inside the transfer: a printf there changed
 * the outcome of the bug these exist to measure. Any pointer may be NULL.
 */
void vkvm_lcd_tx_stats(unsigned long *queued, unsigned long *failed,
                       unsigned long *reaped, unsigned long *shortfalls);

/**
 * Why the driver refused the last chunk, and which chunk of a frame first refused.
 *
 * A name, not a number, because the whole point is that the next step should not be
 * another guess. Returns "ESP_OK" when nothing has been refused.
 */
const char *vkvm_lcd_tx_error(int *chunk_index);

#endif /* VKVM_LCD_H */
