/*
 * On-screen keypad for the libretro frontend.
 *
 * Drawn into the frame that is handed to the frontend, in the space beside the MIDP
 * canvas, and operated through RETRO_DEVICE_POINTER. Nothing outside targets/libretro
 * knows it exists: keys reach MIDP through vkvm_send_key, the same way the buttons do.
 */

#ifndef MICROMIDP_LIBRETRO_KEYPAD_H
#define MICROMIDP_LIBRETRO_KEYPAD_H

#include "libretro.h"

#include <stdint.h>

/**
 * Columns the keypad needs beside a canvas of this size: enough to bring canvas and keypad
 * to the display's aspect, never below what keeps the labels readable, and never more than
 * fits in max_w together with the canvas. 0 if there is no room.
 */
int keypad_width(int canvas_w, int canvas_h, int aspect_w, int aspect_h, int max_w);

/** Where the keypad sits inside the frame, in frame pixels. w == 0 turns it off. */
void keypad_set_region(int x, int y, int w, int h);

int keypad_enabled(void);

/**
 * Read the pointer and send key press/release events for whichever key it is over.
 * frame_w/frame_h map libretro's -0x7fff..0x7fff pointer range onto frame pixels.
 * Releases anything held when the pointer leaves, lifts, or the keypad is turned off.
 */
void keypad_poll(retro_input_state_t input_state, int frame_w, int frame_h);

/** True when the picture on the keypad differs from the last keypad_draw. */
int keypad_needs_draw(void);

/** Paint the keypad into an RGB565 frame. */
void keypad_draw(uint16_t *frame, int frame_w, int frame_h);

#endif /* MICROMIDP_LIBRETRO_KEYPAD_H */
