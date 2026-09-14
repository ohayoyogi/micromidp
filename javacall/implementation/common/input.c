/*
 * Input delivery. See vkvm_input.h for why this is a file of its own.
 */

#include "vkvm_input.h"
#include "vkvm_platform.h"

#include <time.h>

void vkvm_send_key(javacall_key key, javacall_keypress_type type) {
    javanotify_key_event(key, type);
}

void vkvm_tap_key(javacall_key key) {
    javanotify_key_event(key, JAVACALL_KEYPRESSED);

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

    javanotify_key_event(key, JAVACALL_KEYRELEASED);
}

void vkvm_send_pen(int x, int y, javacall_penevent_type type) {
    javanotify_pen_event(x, y, type);
}
