#ifndef MICROMIDP_LIBRETRO_INPUT_H
#define MICROMIDP_LIBRETRO_INPUT_H

#include "libretro.h"
#include <javacall_keypress.h>

typedef void (*vkvm_input_emit_fn)(javacall_key key,
                                   javacall_keypress_type type,
                                   void *opaque);

enum vkvm_input_pad_id {
    VKVM_PAD_UP, VKVM_PAD_DOWN, VKVM_PAD_LEFT, VKVM_PAD_RIGHT,
    VKVM_PAD_A, VKVM_PAD_B, VKVM_PAD_X, VKVM_PAD_Y,
    VKVM_PAD_L, VKVM_PAD_R, VKVM_PAD_L2, VKVM_PAD_R2,
    VKVM_PAD_START, VKVM_PAD_SELECT, VKVM_PAD_COUNT
};

typedef int (*vkvm_input_pad_state_fn)(unsigned id, void *opaque);
typedef void (*vkvm_input_poll_fn)(void *opaque);

typedef struct vkvm_input vkvm_input;

void vkvm_input_init(vkvm_input *input, vkvm_input_emit_fn emit, void *opaque);
void vkvm_input_reset(vkvm_input *input);
void vkvm_input_set_active(vkvm_input *input, int active);
void vkvm_input_keyboard(vkvm_input *input, int down, unsigned keycode,
                         uint32_t character, uint16_t modifiers);
void vkvm_input_poll(vkvm_input *input, vkvm_input_poll_fn poll,
                     vkvm_input_pad_state_fn state, void *opaque);
void vkvm_input_poll_keyboard(vkvm_input *input,
                              int (*state)(unsigned keycode, void *opaque),
                              void *opaque);

/* The public size keeps the core's state static and avoids heap allocation. */
struct vkvm_input {
    vkvm_input_emit_fn emit;
    void *opaque;
    unsigned short source_target[1024];
    unsigned short target_refs[256];
    unsigned char source_down[1024];
    unsigned char active;
};

#endif
