/*
 * Raw input codes to logical keys, loaded from a text file.
 *
 * The mapping is data, not code, because the device it describes has not been measured
 * yet: the KYF31 file shipped with this frontend is taken from public Android .kl files
 * and has to be corrected from a real evdev log. That correction must not need a build.
 *
 * File format, one directive per line, '#' starts a comment:
 *
 *   key <code> <LOGICAL>        Linux EV_KEY code (decimal or 0x..) -> logical key
 *   lid <code> [closed=<0|1>]   EV_SW code that reports the lid; which value means closed
 *                               (default 1, as SW_LID defines it)
 *   device <substring>          only open evdev devices whose name contains this.
 *                               May be repeated. Without any, auto-discovery opens every
 *                               device that can report a mapped key or the lid switch.
 *
 * Later lines override earlier ones for the same code, so a local file can start with an
 * `include`-free copy of the shipped one and change single keys at the end.
 */

#ifndef LDEV_KEYMAP_H
#define LDEV_KEYMAP_H

#include "ldev_keys.h"

#include <stddef.h>

/* KEY_MAX + 1 in <linux/input-event-codes.h>; stable since long before 3.10. */
#define LDEV_KEYMAP_CODES   0x300
#define LDEV_KEYMAP_DEVICES 8
#define LDEV_KEYMAP_NAMELEN 64

typedef struct {
    unsigned char key[LDEV_KEYMAP_CODES];   /* ldev_key per raw code */
    int  lid_code;                          /* EV_SW code, -1 = none */
    int  lid_closed_value;
    int  ndevices;
    char devices[LDEV_KEYMAP_DEVICES][LDEV_KEYMAP_NAMELEN];
} ldev_keymap;

void ldev_keymap_clear(ldev_keymap *map);

/**
 * Apply one line. Blank lines and comments succeed.
 *
 * @return 0 on success; -1 with a message in err otherwise
 */
int ldev_keymap_parse_line(ldev_keymap *map, const char *line, char *err, size_t errlen);

/**
 * Load a file on top of whatever map already holds.
 *
 * @return 0 on success; -1 with "path:line: message" in err otherwise
 */
int ldev_keymap_load(ldev_keymap *map, const char *path, char *err, size_t errlen);

/** LDEV_KEY_NONE for codes out of range or unmapped. */
ldev_key ldev_keymap_lookup(const ldev_keymap *map, int code);

/** Non-zero if the device name passes the `device` filters (always, when there are none). */
int ldev_keymap_device_wanted(const ldev_keymap *map, const char *name);

#endif /* LDEV_KEYMAP_H */
