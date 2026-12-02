/*
 * Input delivery. See vkvm_input.h for why this is a file of its own.
 */

#include "vkvm_input.h"
#include "vkvm_platform.h"

#include <stdint.h>
#include <time.h>

/*
 * Which keys are held, as the KDDI profile's PhoneSystem.getKeyState() reports them:
 * bits 0-9 the digits, 10 '*', 11 '#', 12 up, 13 left, 14 right, 15 down, 16 select,
 * 17-19 soft keys 1-3, 24 clear (KDDI Profile Javadoc, Rev 3.00.00). Every target's keys
 * pass through vkvm_send_key(), so this is the one place that sees them all.
 */
static volatile uint32_t key_bits;

static uint32_t kddi_bit(javacall_key key) {
    if (key >= JAVACALL_KEY_0 && key <= JAVACALL_KEY_9) return 1u << (key - JAVACALL_KEY_0);
    switch (key) {
    case JAVACALL_KEY_ASTERISK:  return 1u << 10;
    case JAVACALL_KEY_POUND:     return 1u << 11;
    case JAVACALL_KEY_UP:        return 1u << 12;
    case JAVACALL_KEY_LEFT:      return 1u << 13;
    case JAVACALL_KEY_RIGHT:     return 1u << 14;
    case JAVACALL_KEY_DOWN:      return 1u << 15;
    case JAVACALL_KEY_SELECT:    return 1u << 16;
    case JAVACALL_KEY_SOFT1:     return 1u << 17;
    case JAVACALL_KEY_SOFT2:     return 1u << 18;
    case JAVACALL_KEY_CLEAR:
    case JAVACALL_KEY_BACKSPACE: return 1u << 24;
    default:                     return 0;
    }
}

unsigned int vkvm_key_bits(void) {
    return key_bits;
}

void vkvm_clear_key_bits(void) {
    key_bits = 0;
}

void vkvm_send_key(javacall_key key, javacall_keypress_type type) {
    uint32_t bit = kddi_bit(key);
    if (type == JAVACALL_KEYRELEASED) {
        key_bits &= ~bit;
    } else {
        key_bits |= bit;
    }
    javanotify_key_event(key, type);
}

void vkvm_tap_key(javacall_key key) {
    vkvm_send_key(key, JAVACALL_KEYPRESSED);

    /*
     * A gap between press and release.
     *
     * Without one, both events land in the queue before MIDP runs a single time slice,
     * and a MIDlet that reacts to the pair -- anything that starts an action on press and
     * stops it on release -- sees a keypress that lasted zero frames and does nothing
     * visible. 30 ms is roughly one frame at 30 Hz: long enough to be noticed, short
     * enough not to read as a hold.
     */
    vkvm_sleep_ms(30);

    vkvm_send_key(key, JAVACALL_KEYRELEASED);
}

void vkvm_send_pen(int x, int y, javacall_penevent_type type) {
    javanotify_pen_event(x, y, type);
}
