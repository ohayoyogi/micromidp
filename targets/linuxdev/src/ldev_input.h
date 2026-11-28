/*
 * Key state, across every input source.
 *
 * Sources report raw transitions -- (source, code, value) with evdev's values -- and the
 * tracker turns them into logical key events. It exists for three reasons:
 *
 *   - Several raw keys may map to one logical key, on one device or several. The logical
 *     key is down while any of them is, so DOWN and UP are emitted on the first press and
 *     the last release, not on each.
 *   - A source can repeat itself or lose events (SYN_DROPPED). A release for a key that
 *     is not down, or a repeat for one that is not, is dropped here instead of reaching
 *     the MIDlet as a key it never saw pressed.
 *   - Focus changes, lid closes and pauses must leave nothing held. release_all emits UP
 *     for every key that is down and forgets the raw state, so a key still physically held
 *     afterwards does nothing until it is released and pressed again.
 *
 * Repeats are passed through as the source sends them; the tracker never generates them.
 * The kernel's autorepeat and a second one here would deliver every repeat twice.
 */

#ifndef LDEV_INPUT_H
#define LDEV_INPUT_H

#include "ldev_keymap.h"
#include "ldev_keys.h"

#define LDEV_INPUT_SOURCES 16

typedef void (*ldev_key_fn)(ldev_key key, ldev_key_state state,
                            int source, int code, void *user);

typedef struct {
    unsigned char  raw_down[LDEV_INPUT_SOURCES][LDEV_KEYMAP_CODES / 8];
    unsigned char  raw_key[LDEV_INPUT_SOURCES][LDEV_KEYMAP_CODES];  /* key at press time */
    unsigned short count[LDEV_KEY_COUNT];
    ldev_key_fn    emit;
    void          *user;
} ldev_tracker;

void ldev_tracker_init(ldev_tracker *t, ldev_key_fn emit, void *user);

/**
 * One raw transition. key is what the code maps to now; LDEV_KEY_NONE is ignored.
 *
 * A release is matched to the key recorded at press time, not to the current mapping,
 * so a keymap change while a key is held cannot leave a logical key down for ever.
 */
void ldev_tracker_raw(ldev_tracker *t, int source, int code, ldev_key key, int value);

int  ldev_tracker_raw_down(const ldev_tracker *t, int source, int code);
int  ldev_tracker_key_down(const ldev_tracker *t, ldev_key key);

/** Emit UP for everything down and forget all raw state. */
void ldev_tracker_release_all(ldev_tracker *t);

/** Release what one source holds -- for a device that went away. */
void ldev_tracker_release_source(ldev_tracker *t, int source);

#endif /* LDEV_INPUT_H */
