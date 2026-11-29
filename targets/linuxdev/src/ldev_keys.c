#include "ldev_keys.h"

#include <javacall_keypress.h>

#include <string.h>

static const char *const names[LDEV_KEY_COUNT] = {
    "NONE",
    "UP", "DOWN", "LEFT", "RIGHT", "OK",
    "SOFT1", "SOFT2", "SOFT3", "SOFT4",
    "BACK", "CALL", "END",
    "DIGIT_0", "DIGIT_1", "DIGIT_2", "DIGIT_3", "DIGIT_4",
    "DIGIT_5", "DIGIT_6", "DIGIT_7", "DIGIT_8", "DIGIT_9",
    "STAR", "HASH"
};

const char *ldev_key_name(ldev_key key) {
    if ((int) key < 0 || key >= LDEV_KEY_COUNT) {
        return "?";
    }
    return names[key];
}

const char *ldev_key_state_name(ldev_key_state state) {
    switch (state) {
    case LDEV_UP:     return "UP";
    case LDEV_DOWN:   return "DOWN";
    case LDEV_REPEAT: return "REPEAT";
    }
    return "?";
}

const char *ldev_lid_name(ldev_lid lid) {
    switch (lid) {
    case LDEV_LID_OPEN:    return "OPEN";
    case LDEV_LID_CLOSED:  return "CLOSED";
    case LDEV_LID_UNKNOWN: return "UNKNOWN";
    }
    return "?";
}

ldev_key ldev_key_parse(const char *name) {
    int i;

    for (i = 1; i < LDEV_KEY_COUNT; i++) {
        if (strcmp(name, names[i]) == 0) {
            return (ldev_key) i;
        }
    }
    return LDEV_KEY_NONE;
}

int ldev_key_to_javacall(ldev_key key, int *out) {
    int k;

    if (key >= LDEV_KEY_DIGIT_0 && key <= LDEV_KEY_DIGIT_9) {
        *out = JAVACALL_KEY_0 + (key - LDEV_KEY_DIGIT_0);
        return 1;
    }
    switch (key) {
    case LDEV_KEY_UP:    k = JAVACALL_KEY_UP;       break;
    case LDEV_KEY_DOWN:  k = JAVACALL_KEY_DOWN;     break;
    case LDEV_KEY_LEFT:  k = JAVACALL_KEY_LEFT;     break;
    case LDEV_KEY_RIGHT: k = JAVACALL_KEY_RIGHT;    break;
    case LDEV_KEY_OK:    k = JAVACALL_KEY_SELECT;   break;
    case LDEV_KEY_SOFT1: k = JAVACALL_KEY_SOFT1;    break;
    case LDEV_KEY_SOFT2: k = JAVACALL_KEY_SOFT2;    break;
    /* MIDP has one "back/clear" key; a handset's clear key is what MIDlets expect here. */
    case LDEV_KEY_BACK:  k = JAVACALL_KEY_CLEAR;    break;
    case LDEV_KEY_CALL:  k = JAVACALL_KEY_SEND;     break;
    case LDEV_KEY_STAR:  k = JAVACALL_KEY_ASTERISK; break;
    case LDEV_KEY_HASH:  k = JAVACALL_KEY_POUND;    break;
    default:
        return 0;
    }
    *out = k;
    return 1;
}
