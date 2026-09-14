/*
 * Where the frame goes.
 *
 * MIDP draws into a buffer this port owns and then asks for it to be shown. Everything
 * above that point is target-independent: MIDP renders into javacall_pixel, which is
 * `unsigned short` -- RGB565 -- on every configuration, regardless of what the display
 * actually is. That was verified the hard way on the fb port, where a 32bpp framebuffer
 * looked like a rendering problem and turned out to be a transfer problem.
 *
 * So the only target-specific thing is this: given a rectangle of RGB565, put it on the
 * screen. One function pointer, installed by whoever is embedding the VM.
 *
 *   the libretro core   hands the buffer to retro_video_refresh_t
 *   a bare desktop run  writes to /dev/fb0, converting to whatever depth it is
 *   the Vita            the same as libretro; there is no separate path
 *
 * Nothing else in the port needs to know which of those it is. That is the same shape as
 * core_font.c on the miniJVM side -- the one file per machine, with the rest untouched.
 */

#ifndef VKVM_VIDEO_H
#define VKVM_VIDEO_H

#include <javacall_defs.h>

/**
 * Present part of the screen buffer.
 *
 * @param pixels  the whole screen buffer, RGB565, width*height entries
 * @param width   buffer width in pixels
 * @param height  buffer height in pixels
 * @param yStart  first row to show, inclusive
 * @param yEnd    last row to show, inclusive
 * @param user    whatever was passed to vkvm_set_present
 *
 * MIDP flushes partial rectangles constantly -- it repaints the dirty region, not the
 * screen -- so this is called far more often with a few rows than with all of them.
 * A sink that ignores yStart/yEnd and always sends everything is correct but wasteful;
 * one that sends only those rows and leaves the rest stale is correct only if the target
 * keeps the previous frame.
 */
typedef void (*vkvm_present_fn)(const javacall_pixel *pixels,
                                int width, int height,
                                int yStart, int yEnd,
                                void *user);

/**
 * Install the sink. Pass NULL to go back to the built-in framebuffer one.
 *
 * Must be called before the VM starts, like the storage roots: MIDP asks for the screen
 * once, on the way up.
 */
void vkvm_set_present(vkvm_present_fn fn, void *user);

/**
 * The screen size MIDP will be told about.
 *
 * Read once, during javacall_lcd_init, and fixed from then on -- exactly as MIDPath reads
 * its screen size once when the toolkit is built. Changing it later does nothing, which
 * is why it is a separate call rather than a field the sink could adjust.
 *
 * Defaults to 176x210: the size the skin resources in this build are drawn for, and the
 * size the fb configuration uses, so an unconfigured run looks like the known-good one.
 */
void vkvm_set_screen_size(int width, int height);

/** The built-in sink: writes to $VKVM_FB_DEVICE, default /dev/fb0. */
void vkvm_fb_present(const javacall_pixel *pixels, int width, int height,
                     int yStart, int yEnd, void *user);

#endif /* VKVM_VIDEO_H */
