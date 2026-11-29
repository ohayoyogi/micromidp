/*
 * Logical keys: the device-independent names every input source is translated into.
 *
 * Three name spaces meet in this frontend and must not be confused:
 *
 *   raw codes      what a source delivers -- a Linux input code (KEY_*, 0..KEY_MAX) for
 *                  evdev. Code 116 on a KYF31 is the power/end key; that it is called
 *                  ENDCALL in Android's .kl files is a fact about Android, not about Linux.
 *   logical keys   this enum. A keymap file turns raw codes into these.
 *   MIDP keys      javacall_key, what javanotify_key_event takes. ldev_key_to_javacall
 *                  is the only place that knows the mapping.
 *
 * Some logical keys have no MIDP equivalent (END, SOFT3, SOFT4). They still exist here
 * because the host policy acts on them; whether a MIDlet ever sees them is the policy's
 * decision, not the source's.
 */

#ifndef LDEV_KEYS_H
#define LDEV_KEYS_H

typedef enum {
    LDEV_KEY_NONE = 0,
    LDEV_KEY_UP, LDEV_KEY_DOWN, LDEV_KEY_LEFT, LDEV_KEY_RIGHT, LDEV_KEY_OK,
    LDEV_KEY_SOFT1, LDEV_KEY_SOFT2, LDEV_KEY_SOFT3, LDEV_KEY_SOFT4,
    LDEV_KEY_BACK, LDEV_KEY_CALL, LDEV_KEY_END,
    LDEV_KEY_DIGIT_0, LDEV_KEY_DIGIT_1, LDEV_KEY_DIGIT_2, LDEV_KEY_DIGIT_3,
    LDEV_KEY_DIGIT_4, LDEV_KEY_DIGIT_5, LDEV_KEY_DIGIT_6, LDEV_KEY_DIGIT_7,
    LDEV_KEY_DIGIT_8, LDEV_KEY_DIGIT_9,
    LDEV_KEY_STAR, LDEV_KEY_HASH,
    LDEV_KEY_COUNT
} ldev_key;

/* evdev's own values, so a raw EV_KEY value passes through unchanged. */
typedef enum {
    LDEV_UP     = 0,
    LDEV_DOWN   = 1,
    LDEV_REPEAT = 2
} ldev_key_state;

typedef enum {
    LDEV_LID_UNKNOWN = 0,
    LDEV_LID_OPEN,
    LDEV_LID_CLOSED
} ldev_lid;

const char *ldev_key_name(ldev_key key);
const char *ldev_key_state_name(ldev_key_state state);
const char *ldev_lid_name(ldev_lid lid);

/** LDEV_KEY_NONE if the name is not a logical key. Case-sensitive, as written above. */
ldev_key ldev_key_parse(const char *name);

/**
 * The MIDP key for a logical key.
 *
 * @return non-zero and *out set when MIDP has one; zero when it does not (END, SOFT3,
 *         SOFT4), in which case the key can only be consumed by the host policy.
 */
int ldev_key_to_javacall(ldev_key key, int *out);

#endif /* LDEV_KEYS_H */
