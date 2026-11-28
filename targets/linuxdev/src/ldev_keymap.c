#include "ldev_keymap.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void ldev_keymap_clear(ldev_keymap *map) {
    memset(map, 0, sizeof(*map));
    map->lid_code = -1;
    map->lid_closed_value = 1;
}

static int parse_code(const char *s, int *out) {
    char *end;
    long  v = strtol(s, &end, 0);

    if (end == s || *end != '\0' || v < 0 || v >= LDEV_KEYMAP_CODES) {
        return -1;
    }
    *out = (int) v;
    return 0;
}

int ldev_keymap_parse_line(ldev_keymap *map, const char *line, char *err, size_t errlen) {
    char  buf[256];
    char *tok[4];
    int   ntok = 0;
    char *p;

    snprintf(buf, sizeof(buf), "%s", line);
    p = strchr(buf, '#');
    if (p != NULL) {
        *p = '\0';
    }
    for (p = strtok(buf, " \t\r\n"); p != NULL && ntok < 4; p = strtok(NULL, " \t\r\n")) {
        tok[ntok++] = p;
    }
    if (ntok == 0) {
        return 0;
    }

    if (strcmp(tok[0], "key") == 0) {
        int code;
        ldev_key key;

        if (ntok != 3) {
            snprintf(err, errlen, "expected: key <code> <LOGICAL>");
            return -1;
        }
        if (parse_code(tok[1], &code) != 0) {
            snprintf(err, errlen, "bad key code '%s'", tok[1]);
            return -1;
        }
        key = ldev_key_parse(tok[2]);
        if (key == LDEV_KEY_NONE && strcmp(tok[2], "NONE") != 0) {
            snprintf(err, errlen, "unknown logical key '%s'", tok[2]);
            return -1;
        }
        map->key[code] = (unsigned char) key;
        return 0;
    }

    if (strcmp(tok[0], "lid") == 0) {
        int code;

        if (ntok < 2 || ntok > 3) {
            snprintf(err, errlen, "expected: lid <code> [closed=0|1]");
            return -1;
        }
        if (parse_code(tok[1], &code) != 0) {
            snprintf(err, errlen, "bad switch code '%s'", tok[1]);
            return -1;
        }
        map->lid_code = code;
        map->lid_closed_value = 1;
        if (ntok == 3) {
            if (strcmp(tok[2], "closed=1") == 0) {
                map->lid_closed_value = 1;
            } else if (strcmp(tok[2], "closed=0") == 0) {
                map->lid_closed_value = 0;
            } else {
                snprintf(err, errlen, "expected closed=0 or closed=1, got '%s'", tok[2]);
                return -1;
            }
        }
        return 0;
    }

    if (strcmp(tok[0], "device") == 0) {
        /* The name may contain spaces: take the rest of the line, not the next token. */
        const char *rest = strstr(line, "device") + strlen("device");
        char  name[LDEV_KEYMAP_NAMELEN];
        size_t n;

        while (*rest == ' ' || *rest == '\t') {
            rest++;
        }
        snprintf(name, sizeof(name), "%s", rest);
        p = strchr(name, '#');
        if (p != NULL) {
            *p = '\0';
        }
        n = strlen(name);
        while (n > 0 && isspace((unsigned char) name[n - 1])) {
            name[--n] = '\0';
        }
        if (n == 0) {
            snprintf(err, errlen, "expected: device <name substring>");
            return -1;
        }
        if (map->ndevices >= LDEV_KEYMAP_DEVICES) {
            snprintf(err, errlen, "too many device lines (max %d)", LDEV_KEYMAP_DEVICES);
            return -1;
        }
        snprintf(map->devices[map->ndevices++], LDEV_KEYMAP_NAMELEN, "%s", name);
        return 0;
    }

    snprintf(err, errlen, "unknown directive '%s'", tok[0]);
    return -1;
}

int ldev_keymap_load(ldev_keymap *map, const char *path, char *err, size_t errlen) {
    FILE *f = fopen(path, "r");
    char  line[256];
    char  msg[160];
    int   lineno = 0;

    if (f == NULL) {
        snprintf(err, errlen, "%s: cannot open", path);
        return -1;
    }
    while (fgets(line, sizeof(line), f) != NULL) {
        lineno++;
        if (ldev_keymap_parse_line(map, line, msg, sizeof(msg)) != 0) {
            snprintf(err, errlen, "%s:%d: %s", path, lineno, msg);
            fclose(f);
            return -1;
        }
    }
    fclose(f);
    return 0;
}

ldev_key ldev_keymap_lookup(const ldev_keymap *map, int code) {
    if (code < 0 || code >= LDEV_KEYMAP_CODES) {
        return LDEV_KEY_NONE;
    }
    return (ldev_key) map->key[code];
}

int ldev_keymap_device_wanted(const ldev_keymap *map, const char *name) {
    int i;

    if (map->ndevices == 0) {
        return 1;
    }
    for (i = 0; i < map->ndevices; i++) {
        if (strstr(name, map->devices[i]) != NULL) {
            return 1;
        }
    }
    return 0;
}
