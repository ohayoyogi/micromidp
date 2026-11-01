#include "ldev_input.h"

#include <string.h>

void ldev_tracker_init(ldev_tracker *t, ldev_key_fn emit, void *user) {
    memset(t, 0, sizeof(*t));
    t->emit = emit;
    t->user = user;
}

static int valid(int source, int code) {
    return source >= 0 && source < LDEV_INPUT_SOURCES &&
           code >= 0 && code < LDEV_KEYMAP_CODES;
}

int ldev_tracker_raw_down(const ldev_tracker *t, int source, int code) {
    if (!valid(source, code)) {
        return 0;
    }
    return (t->raw_down[source][code >> 3] >> (code & 7)) & 1;
}

int ldev_tracker_key_down(const ldev_tracker *t, ldev_key key) {
    return key > LDEV_KEY_NONE && key < LDEV_KEY_COUNT && t->count[key] > 0;
}

static void set_raw(ldev_tracker *t, int source, int code, int down) {
    unsigned char bit = (unsigned char) (1u << (code & 7));

    if (down) {
        t->raw_down[source][code >> 3] |= bit;
    } else {
        t->raw_down[source][code >> 3] &= (unsigned char) ~bit;
    }
}

static void release_raw(ldev_tracker *t, int source, int code) {
    ldev_key k = (ldev_key) t->raw_key[source][code];

    set_raw(t, source, code, 0);
    t->raw_key[source][code] = LDEV_KEY_NONE;
    if (k != LDEV_KEY_NONE && t->count[k] > 0 && --t->count[k] == 0) {
        t->emit(k, LDEV_UP, source, code, t->user);
    }
}

void ldev_tracker_raw(ldev_tracker *t, int source, int code, ldev_key key, int value) {
    int was_down;

    if (!valid(source, code)) {
        return;
    }
    was_down = ldev_tracker_raw_down(t, source, code);

    switch (value) {
    case LDEV_DOWN:
        if (was_down || key == LDEV_KEY_NONE || key >= LDEV_KEY_COUNT) {
            return;
        }
        set_raw(t, source, code, 1);
        t->raw_key[source][code] = (unsigned char) key;
        if (t->count[key]++ == 0) {
            t->emit(key, LDEV_DOWN, source, code, t->user);
        }
        break;
    case LDEV_UP:
        if (was_down) {
            release_raw(t, source, code);
        }
        break;
    case LDEV_REPEAT:
        if (was_down) {
            t->emit((ldev_key) t->raw_key[source][code], LDEV_REPEAT, source, code, t->user);
        }
        break;
    default:
        break;
    }
}

void ldev_tracker_release_source(ldev_tracker *t, int source) {
    int code;

    if (source < 0 || source >= LDEV_INPUT_SOURCES) {
        return;
    }
    for (code = 0; code < LDEV_KEYMAP_CODES; code++) {
        if (ldev_tracker_raw_down(t, source, code)) {
            release_raw(t, source, code);
        }
    }
}

void ldev_tracker_release_all(ldev_tracker *t) {
    int s;

    for (s = 0; s < LDEV_INPUT_SOURCES; s++) {
        ldev_tracker_release_source(t, s);
    }
}
