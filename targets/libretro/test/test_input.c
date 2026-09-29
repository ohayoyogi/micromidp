#include "../src/libretro_input.h"

#include <assert.h>
#include <stdio.h>

struct event { javacall_key key; javacall_keypress_type type; };
static struct event events[128];
static unsigned event_count;
static int pad_state[VKVM_PAD_COUNT];
static int keyboard_state[512];

static void emit(javacall_key key, javacall_keypress_type type, void *opaque) {
    (void) opaque;
    assert(event_count < sizeof(events) / sizeof(events[0]));
    events[event_count++] = (struct event) { key, type };
}
static int state(unsigned id, void *opaque) { (void) opaque; return pad_state[id]; }
static int key_state(unsigned keycode, void *opaque) {
    (void) opaque;
    return keyboard_state[keycode];
}
static void clear_events(void) { event_count = 0; }

int main(void) {
    vkvm_input input;
    unsigned i;
    vkvm_input_init(&input, emit, NULL);
    vkvm_input_set_active(&input, 1);

    for (i = 0; i < 10; i++) {
        vkvm_input_keyboard(&input, 1, RETROK_0 + i, 0, 0);
        vkvm_input_keyboard(&input, 0, RETROK_0 + i, 0, 0);
    }
    assert(event_count == 20);
    for (i = 0; i < 10; i++) {
        assert(events[i * 2].key == (javacall_key) ('0' + i));
        assert(events[i * 2].type == JAVACALL_KEYPRESSED);
        assert(events[i * 2 + 1].type == JAVACALL_KEYRELEASED);
    }

    clear_events();
    for (i = 0; i < 10; i++) {
        vkvm_input_keyboard(&input, 1, RETROK_KP0 + i, 0, 0);
        vkvm_input_keyboard(&input, 0, RETROK_KP0 + i, 0, 0);
    }
    assert(event_count == 20);
    for (i = 0; i < 10; i++) {
        assert(events[i * 2].key == (javacall_key) ('0' + i));
        assert(events[i * 2 + 1].key == events[i * 2].key);
        assert(events[i * 2 + 1].type == JAVACALL_KEYRELEASED);
    }

    clear_events();
    vkvm_input_keyboard(&input, 1, RETROK_UP, 0, 0);
    vkvm_input_keyboard(&input, 0, RETROK_UP, 0, RETROKMOD_SHIFT);
    vkvm_input_keyboard(&input, 1, RETROK_F1, 0, 0);
    vkvm_input_keyboard(&input, 0, RETROK_F1, 0, 0);
    vkvm_input_keyboard(&input, 1, RETROK_BACKSPACE, 0, 0);
    vkvm_input_keyboard(&input, 0, RETROK_BACKSPACE, 0, 0);
    assert(event_count == 6 && events[0].key == JAVACALL_KEY_UP &&
           events[2].key == JAVACALL_KEY_SOFT1 &&
           events[4].key == JAVACALL_KEY_BACKSPACE);

    clear_events();
    vkvm_input_keyboard(&input, 1, RETROK_3, 0, RETROKMOD_SHIFT);
    assert(event_count == 0);
    vkvm_input_keyboard(&input, 1, RETROK_UNKNOWN, '#', RETROKMOD_SHIFT);
    assert(event_count == 2 && events[0].key == JAVACALL_KEY_POUND);

    clear_events();
    vkvm_input_keyboard(&input, 1, RETROK_KP5, 0, 0);
    vkvm_input_keyboard(&input, 0, RETROK_KP5, 0, RETROKMOD_SHIFT);
    assert(event_count == 2 && events[0].key == JAVACALL_KEY_5);

    clear_events();
    pad_state[VKVM_PAD_B] = 1;
    vkvm_input_poll(&input, NULL, state, NULL);
    vkvm_input_keyboard(&input, 1, RETROK_RETURN, 0, 0);
    pad_state[VKVM_PAD_B] = 0;
    vkvm_input_poll(&input, NULL, state, NULL);
    vkvm_input_keyboard(&input, 0, RETROK_RETURN, 0, 0);
    assert(event_count == 2 && events[0].key == JAVACALL_KEY_SELECT &&
           events[1].type == JAVACALL_KEYRELEASED);

    clear_events();
    vkvm_input_keyboard(&input, 1, RETROK_3, '#', RETROKMOD_SHIFT);
    vkvm_input_keyboard(&input, 1, RETROK_3, '#', RETROKMOD_SHIFT);
    vkvm_input_keyboard(&input, 0, RETROK_3, 0, 0);
    assert(event_count == 3 && events[0].key == JAVACALL_KEY_POUND &&
           events[1].type == JAVACALL_KEYREPEATED && events[2].type == JAVACALL_KEYRELEASED);

    clear_events();
    vkvm_input_keyboard(&input, 1, RETROK_UNKNOWN, '*', 0);
    vkvm_input_keyboard(&input, 0, RETROK_UNKNOWN, 0, 0);
    vkvm_input_keyboard(&input, 1, RETROK_KP_DIVIDE, 0, 0);
    vkvm_input_keyboard(&input, 0, RETROK_KP_DIVIDE, 0, 0);
    assert(event_count == 4 && events[0].key == JAVACALL_KEY_ASTERISK &&
           events[2].key == JAVACALL_KEY_POUND);

    /* JIS keyboards without a keypad: keycodes work even without characters.
     * A second physical alias must not release the still-held phone key. */
    clear_events();
    vkvm_input_keyboard(&input, 1, RETROK_PERIOD, 0, 0);
    vkvm_input_keyboard(&input, 1, RETROK_KP_MULTIPLY, 0, 0);
    vkvm_input_keyboard(&input, 0, RETROK_PERIOD, 0, RETROKMOD_SHIFT);
    assert(event_count == 1 && events[0].key == JAVACALL_KEY_ASTERISK);
    vkvm_input_keyboard(&input, 0, RETROK_KP_MULTIPLY, 0, 0);
    vkvm_input_keyboard(&input, 1, RETROK_SLASH, '/', 0);
    vkvm_input_keyboard(&input, 0, RETROK_SLASH, 0, 0);
    assert(event_count == 4 && events[1].type == JAVACALL_KEYRELEASED &&
           events[2].key == JAVACALL_KEY_POUND &&
           events[2].type == JAVACALL_KEYPRESSED &&
           events[3].key == JAVACALL_KEY_POUND &&
           events[3].type == JAVACALL_KEYRELEASED);

    clear_events();
    keyboard_state[RETROK_PERIOD] = keyboard_state[RETROK_SLASH] = 1;
    vkvm_input_poll_keyboard(&input, key_state, NULL);
    vkvm_input_poll_keyboard(&input, key_state, NULL);
    assert(event_count == 2 && events[0].key == JAVACALL_KEY_ASTERISK &&
           events[1].key == JAVACALL_KEY_POUND);
    keyboard_state[RETROK_PERIOD] = keyboard_state[RETROK_SLASH] = 0;
    vkvm_input_poll_keyboard(&input, key_state, NULL);
    assert(event_count == 4 && events[2].key == JAVACALL_KEY_ASTERISK &&
           events[2].type == JAVACALL_KEYRELEASED &&
           events[3].key == JAVACALL_KEY_POUND &&
           events[3].type == JAVACALL_KEYRELEASED);

    clear_events();
    pad_state[VKVM_PAD_A] = 1;
    pad_state[VKVM_PAD_Y] = 1;
    vkvm_input_poll(&input, NULL, state, NULL);
    assert(event_count == 2);
    pad_state[VKVM_PAD_A] = 0;
    vkvm_input_poll(&input, NULL, state, NULL);
    assert(event_count == 3 && events[2].key == JAVACALL_KEY_9);
    pad_state[VKVM_PAD_Y] = 0;
    vkvm_input_poll(&input, NULL, state, NULL);
    assert(event_count == 4 && events[3].key == JAVACALL_KEY_1);

    clear_events();
    pad_state[VKVM_PAD_START] = 1;
    pad_state[VKVM_PAD_UP] = 1;
    vkvm_input_poll(&input, NULL, state, NULL);
    assert(event_count == 1 && events[0].key == JAVACALL_KEY_8);
    pad_state[VKVM_PAD_UP] = 0;
    pad_state[VKVM_PAD_B] = pad_state[VKVM_PAD_L] = pad_state[VKVM_PAD_R] = 1;
    vkvm_input_poll(&input, NULL, state, NULL);
    assert(event_count == 5 && events[1].key == JAVACALL_KEY_8 &&
           events[1].type == JAVACALL_KEYRELEASED &&
           events[2].key == JAVACALL_KEY_5 &&
           events[3].key == JAVACALL_KEY_ASTERISK &&
           events[4].key == JAVACALL_KEY_POUND);
    pad_state[VKVM_PAD_B] = pad_state[VKVM_PAD_L] = pad_state[VKVM_PAD_R] = 0;
    pad_state[VKVM_PAD_START] = 0;
    vkvm_input_poll(&input, NULL, state, NULL);
    assert(event_count == 8);

    clear_events();
    pad_state[VKVM_PAD_START] = pad_state[VKVM_PAD_UP] = 1;
    vkvm_input_poll(&input, NULL, state, NULL);
    assert(event_count == 1 && events[0].key == JAVACALL_KEY_8);
    pad_state[VKVM_PAD_START] = 0;
    vkvm_input_poll(&input, NULL, state, NULL);
    assert(event_count == 1);
    pad_state[VKVM_PAD_UP] = 0;
    vkvm_input_poll(&input, NULL, state, NULL);
    assert(event_count == 2 && events[1].key == JAVACALL_KEY_8 &&
           events[1].type == JAVACALL_KEYRELEASED);

    clear_events();
    pad_state[VKVM_PAD_L] = pad_state[VKVM_PAD_R] = 1;
    pad_state[VKVM_PAD_START] = pad_state[VKVM_PAD_SELECT] = 1;
    vkvm_input_poll(&input, NULL, state, NULL);
    assert(event_count == 0);
    pad_state[VKVM_PAD_L] = pad_state[VKVM_PAD_R] = 0;
    pad_state[VKVM_PAD_START] = pad_state[VKVM_PAD_SELECT] = 0;
    vkvm_input_poll(&input, NULL, state, NULL);
    assert(event_count == 0);

    clear_events();
    keyboard_state[RETROK_5] = 1;
    vkvm_input_poll_keyboard(&input, key_state, NULL);
    assert(event_count == 1 && events[0].key == JAVACALL_KEY_5);
    keyboard_state[RETROK_5] = 0;
    vkvm_input_poll_keyboard(&input, key_state, NULL);
    assert(event_count == 2 && events[1].type == JAVACALL_KEYRELEASED);

    clear_events();
    vkvm_input_keyboard(&input, 1, RETROK_RETURN, 0, 0);
    vkvm_input_keyboard(&input, 1, RETROK_KP_ENTER, 0, 0);
    vkvm_input_keyboard(&input, 0, RETROK_RETURN, 0, 0);
    assert(event_count == 1 && events[0].key == JAVACALL_KEY_SELECT);
    vkvm_input_set_active(&input, 0);
    assert(event_count == 1);
    vkvm_input_set_active(&input, 1);
    vkvm_input_keyboard(&input, 1, RETROK_5, 0, 0);
    vkvm_input_keyboard(&input, 0, RETROK_5, 0, 0);
    assert(event_count == 3 && events[1].key == JAVACALL_KEY_5 &&
           events[2].type == JAVACALL_KEYRELEASED);
    vkvm_input_keyboard(&input, 1, RETROK_6, 0, 0);
    vkvm_input_reset(&input);
    assert(event_count == 5 && events[4].key == JAVACALL_KEY_6 &&
           events[4].type == JAVACALL_KEYRELEASED);

    puts("libretro input tests: OK");
    return 0;
}
