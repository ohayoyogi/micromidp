#include "libretro_input.h"

#include <string.h>

#define KEYBOARD_SOURCE 512u
#define KEYBOARD_POLL_SOURCE 700u
#define PAD_SOURCE      900u

static const struct {
    unsigned id;
    javacall_key key;
} PAD_MAP[] = {
    { VKVM_PAD_UP,    JAVACALL_KEY_UP },
    { VKVM_PAD_DOWN,  JAVACALL_KEY_DOWN },
    { VKVM_PAD_LEFT,  JAVACALL_KEY_LEFT },
    { VKVM_PAD_RIGHT, JAVACALL_KEY_RIGHT },
    { VKVM_PAD_A,     JAVACALL_KEY_9 },
    { VKVM_PAD_B,     JAVACALL_KEY_SELECT },
    { VKVM_PAD_X,     JAVACALL_KEY_3 },
    { VKVM_PAD_Y,     JAVACALL_KEY_1 },
    { VKVM_PAD_L,     JAVACALL_KEY_SOFT1 },
    { VKVM_PAD_R,     JAVACALL_KEY_SOFT2 },
    { VKVM_PAD_L2,    JAVACALL_KEY_7 },
    { VKVM_PAD_R2,    JAVACALL_KEY_0 }
};

/* Start is a held modifier for the keys that have no spare physical button on
 * Vita.  The base layer remains useful for ordinary MIDlets; the modifier layer
 * follows the phone keypad's directional layout. */
static javacall_key pad_key(unsigned id, int numeric_layer) {
    if (!numeric_layer) {
        unsigned i;
        for (i = 0; i < sizeof(PAD_MAP) / sizeof(PAD_MAP[0]); i++) {
            if (PAD_MAP[i].id == id) {
                return PAD_MAP[i].key;
            }
        }
        return (javacall_key) 0;
    }

    switch (id) {
    case VKVM_PAD_UP:    return JAVACALL_KEY_8;
    case VKVM_PAD_DOWN:  return JAVACALL_KEY_2;
    case VKVM_PAD_LEFT:  return JAVACALL_KEY_4;
    case VKVM_PAD_RIGHT: return JAVACALL_KEY_6;
    case VKVM_PAD_B:     return JAVACALL_KEY_5;
    case VKVM_PAD_L:     return JAVACALL_KEY_ASTERISK;
    case VKVM_PAD_R:     return JAVACALL_KEY_POUND;
    default:             return pad_key(id, 0);
    }
}

static unsigned target_index(javacall_key key) {
    return (unsigned) ((int) key + 32);
}

static void source_event(vkvm_input *in, unsigned source, javacall_key key,
                         javacall_keypress_type type) {
    unsigned target;
    int was_down;

    if (!in->active || source >= 1024 || key == (javacall_key) 0) {
        return;
    }
    target = target_index(key);
    if (target >= 256) {
        return;
    }
    was_down = in->source_down[source] != 0;
    if (type == JAVACALL_KEYRELEASED) {
        if (!was_down) {
            return;
        }
        in->source_down[source] = 0;
        if (in->target_refs[target] != 0 && --in->target_refs[target] == 0) {
            in->emit(key, JAVACALL_KEYRELEASED, in->opaque);
        }
        return;
    }
    if (type == JAVACALL_KEYREPEATED) {
        if (was_down && in->emit) {
            in->emit(key, type, in->opaque);
        }
        return;
    }
    if (was_down) {
        return;
    }
    in->source_down[source] = 1;
    in->source_target[source] = (unsigned short) target;
    if (in->target_refs[target]++ == 0 && in->emit) {
        in->emit(key, JAVACALL_KEYPRESSED, in->opaque);
    }
}

static void source_state(vkvm_input *in, unsigned source, int down,
                         javacall_key key) {
    if (!down) {
        if (in->source_down[source]) {
            javacall_key old_key =
                (javacall_key) ((int) in->source_target[source] - 32);
            source_event(in, source, old_key, JAVACALL_KEYRELEASED);
        }
        return;
    }
    /* The modifier is sampled when the physical button goes down. Holding a
     * direction while releasing Start must not create a spurious navigation
     * event after a numeric key was entered. */
    if (!in->source_down[source]) {
        source_event(in, source, key, JAVACALL_KEYPRESSED);
    }
}

static javacall_key keycode_key(unsigned keycode) {
    if (keycode >= RETROK_0 && keycode <= RETROK_9) {
        return (javacall_key) ('0' + keycode - RETROK_0);
    }
    if (keycode >= RETROK_KP0 && keycode <= RETROK_KP9) {
        return (javacall_key) ('0' + keycode - RETROK_KP0);
    }
    switch (keycode) {
    case RETROK_UP: return JAVACALL_KEY_UP;
    case RETROK_DOWN: return JAVACALL_KEY_DOWN;
    case RETROK_LEFT: return JAVACALL_KEY_LEFT;
    case RETROK_RIGHT: return JAVACALL_KEY_RIGHT;
    case RETROK_RETURN:
    case RETROK_KP_ENTER: return JAVACALL_KEY_SELECT;
    case RETROK_F1: return JAVACALL_KEY_SOFT1;
    case RETROK_F2: return JAVACALL_KEY_SOFT2;
    case RETROK_BACKSPACE: return JAVACALL_KEY_BACKSPACE;
    /* Adjacent unshifted keys for keyboards without a numeric keypad. */
    case RETROK_PERIOD:
    case RETROK_KP_MULTIPLY: return JAVACALL_KEY_ASTERISK;
    case RETROK_SLASH:
    case RETROK_KP_DIVIDE: return JAVACALL_KEY_POUND;
    default: return (javacall_key) 0;
    }
}

static javacall_key character_key(uint32_t character) {
    if ((character >= '0' && character <= '9') || character == '*' || character == '#') {
        return (javacall_key) character;
    }
    return (javacall_key) 0;
}

void vkvm_input_init(vkvm_input *input, vkvm_input_emit_fn emit, void *opaque) {
    memset(input, 0, sizeof(*input));
    memset(input->source_target, 0xff, sizeof(input->source_target));
    input->emit = emit;
    input->opaque = opaque;
}

void vkvm_input_reset(vkvm_input *input) {
    unsigned i;
    if (input->active && input->emit) {
        for (i = 0; i < 256; i++) {
            if (input->target_refs[i] != 0) {
                input->emit((javacall_key) ((int) i - 32), JAVACALL_KEYRELEASED,
                            input->opaque);
            }
        }
    }
    memset(input->source_down, 0, sizeof(input->source_down));
    memset(input->target_refs, 0, sizeof(input->target_refs));
    memset(input->source_target, 0xff, sizeof(input->source_target));
}

void vkvm_input_set_active(vkvm_input *input, int active) {
    if (!active) {
        /* The VM queue may already be destroyed on a VM-exit callback. Clear
         * ownership before resetting so teardown never emits into that queue. */
        input->active = 0;
        vkvm_input_reset(input);
        return;
    }
    input->active = 1;
}

void vkvm_input_keyboard(vkvm_input *input, int down, unsigned keycode,
                         uint32_t character, uint16_t modifiers) {
    javacall_key key;
    unsigned source;
    (void) modifiers;
    if (keycode >= 512) {
        keycode = 0;
    }
    source = KEYBOARD_SOURCE + keycode;
    /* Some frontends report Shift+3/8 as a keycode event with no character,
     * followed by a character-only symbol. Do not emit the unshifted digit in
     * that split form; keypad aliases remain available as physical fallbacks. */
    if (down && character == 0 && (modifiers & RETROKMOD_SHIFT) &&
        (keycode == RETROK_3 || keycode == RETROK_8)) {
        return;
    }
    if (!down) {
        if (input->source_down[source]) {
            key = (javacall_key) ((int) input->source_target[source] - 32);
            source_event(input, source, key, JAVACALL_KEYRELEASED);
        }
        return;
    }
    key = keycode_key(keycode);
    /* Character data wins for layout-sensitive shifted digit key events. */
    if (character == '#' || character == '*') {
        key = character_key(character);
    }
    if (input->source_down[source]) {
        key = (javacall_key) ((int) input->source_target[source] - 32);
        source_event(input, source, key, JAVACALL_KEYREPEATED);
        return;
    }
    if (key == (javacall_key) 0) {
        key = character_key(character);
    }
    if (key != (javacall_key) 0) {
        source_event(input, source, key, JAVACALL_KEYPRESSED);
        /* Character-only events have no reliable physical key release. Treat each
         * character as a short tap; keycode events retain press/release state. */
        if (keycode == RETROK_UNKNOWN) {
            source_event(input, source, key, JAVACALL_KEYRELEASED);
        }
    }
}

void vkvm_input_poll_keyboard(vkvm_input *input,
                              int (*state)(unsigned keycode, void *opaque),
                              void *opaque) {
    static const unsigned keys[] = {
        RETROK_UP, RETROK_DOWN, RETROK_LEFT, RETROK_RIGHT,
        RETROK_RETURN, RETROK_KP_ENTER, RETROK_F1, RETROK_F2,
        RETROK_BACKSPACE, RETROK_KP_MULTIPLY, RETROK_KP_DIVIDE,
        RETROK_PERIOD, RETROK_SLASH,
        RETROK_0, RETROK_1, RETROK_2, RETROK_3, RETROK_4,
        RETROK_5, RETROK_6, RETROK_7, RETROK_8, RETROK_9,
        RETROK_KP0, RETROK_KP1, RETROK_KP2, RETROK_KP3, RETROK_KP4,
        RETROK_KP5, RETROK_KP6, RETROK_KP7, RETROK_KP8, RETROK_KP9
    };
    unsigned i;
    if (!state) return;
    for (i = 0; i < sizeof(keys) / sizeof(keys[0]); i++) {
        unsigned source = KEYBOARD_POLL_SOURCE + keys[i];
        javacall_key key = keycode_key(keys[i]);
        int down = state(keys[i], opaque) != 0;
        if (down != (int) input->source_down[source]) {
            source_event(input, source, key,
                         down ? JAVACALL_KEYPRESSED : JAVACALL_KEYRELEASED);
        }
    }
}

void vkvm_input_poll(vkvm_input *input, vkvm_input_poll_fn poll,
                     vkvm_input_pad_state_fn state, void *opaque) {
    unsigned i;
    int combo = 0;
    int numeric_layer;
    int down[VKVM_PAD_COUNT];
    if (poll) poll(opaque);
    if (!state) return;
    for (i = 0; i < VKVM_PAD_COUNT; i++) down[i] = state(i, opaque) ? 1 : 0;
    combo = down[VKVM_PAD_L] && down[VKVM_PAD_R] &&
            down[VKVM_PAD_START] && down[VKVM_PAD_SELECT];
    numeric_layer = down[VKVM_PAD_START] && !combo;
    if (combo) {
        down[VKVM_PAD_L] = 0;
        down[VKVM_PAD_R] = 0;
    }
    for (i = 0; i < VKVM_PAD_COUNT; i++) {
        javacall_key key = pad_key(i, numeric_layer);
        if (key != (javacall_key) 0) {
            source_state(input, PAD_SOURCE + i, down[i], key);
        }
    }
}
