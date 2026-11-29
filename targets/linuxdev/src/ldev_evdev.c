#define _GNU_SOURCE /* versionsort */

#include "ldev_evdev.h"
#include "ldev_log.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

#define BITS_LONG (sizeof(unsigned long) * 8)
#define NLONGS(n) (((n) + BITS_LONG - 1) / BITS_LONG)

static int test_bit(int bit, const unsigned long *arr) {
    return (int) ((arr[bit / BITS_LONG] >> (bit % BITS_LONG)) & 1UL);
}

/* What the device can report that the keymap gives a meaning to. */
static void describe_caps(int fd, const ldev_keymap *map, int *nkeys, int *has_lid) {
    unsigned long evbits[NLONGS(EV_CNT)];
    unsigned long keybits[NLONGS(KEY_CNT)];
    unsigned long swbits[NLONGS(SW_CNT)];
    int code;

    *nkeys = 0;
    *has_lid = 0;
    memset(evbits, 0, sizeof(evbits));
    memset(keybits, 0, sizeof(keybits));
    memset(swbits, 0, sizeof(swbits));
    if (ioctl(fd, EVIOCGBIT(0, sizeof(evbits)), evbits) < 0) {
        return;
    }
    if (test_bit(EV_KEY, evbits) &&
        ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(keybits)), keybits) >= 0) {
        for (code = 0; code < KEY_CNT && code < LDEV_KEYMAP_CODES; code++) {
            if (test_bit(code, keybits) && ldev_keymap_lookup(map, code) != LDEV_KEY_NONE) {
                (*nkeys)++;
            }
        }
    }
    if (map->lid_code >= 0 && map->lid_code < SW_CNT && test_bit(EV_SW, evbits) &&
        ioctl(fd, EVIOCGBIT(EV_SW, sizeof(swbits)), swbits) >= 0) {
        *has_lid = test_bit(map->lid_code, swbits);
    }
}

int ldev_evdev_open(ldev_evdev *e, const char *path, int source, const ldev_keymap *map,
                    int force, char *err, size_t errlen) {
    int nkeys, has_lid;

    memset(e, 0, sizeof(*e));
    e->fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (e->fd < 0) {
        snprintf(err, errlen, "evdev: %s: %s", path, strerror(errno));
        return -1;
    }
    e->source = source;
    e->is_device = 1;
    e->map = map;
    snprintf(e->path, sizeof(e->path), "%s", path);
    if (ioctl(e->fd, EVIOCGNAME(sizeof(e->name) - 1), e->name) < 0) {
        snprintf(e->name, sizeof(e->name), "?");
    }

    describe_caps(e->fd, map, &nkeys, &has_lid);
    if (!force && nkeys == 0 && !has_lid) {
        snprintf(err, errlen, "evdev: %s '%s' reports no mapped key and no lid switch",
                 path, e->name);
        close(e->fd);
        e->fd = -1;
        return -1;
    }
    ldev_log("evdev: %s '%s' source %d: %d mapped keys%s\n",
             path, e->name, source, nkeys, has_lid ? ", lid switch" : "");
    return 0;
}

void ldev_evdev_attach_fd(ldev_evdev *e, int fd, const char *label, int source,
                          const ldev_keymap *map) {
    memset(e, 0, sizeof(*e));
    e->fd = fd;
    e->source = source;
    e->map = map;
    snprintf(e->path, sizeof(e->path), "%s", label);
    snprintf(e->name, sizeof(e->name), "%s", label);
}

static int event_node(const struct dirent *d) {
    return strncmp(d->d_name, "event", 5) == 0;
}

int ldev_evdev_discover(const char *dir, ldev_evdev *out, int max, int first_source,
                        const ldev_keymap *map) {
    struct dirent **names;
    int n, i, opened = 0;

    n = scandir(dir, &names, event_node, versionsort);
    if (n < 0) {
        ldev_log("evdev: cannot list %s: %s\n", dir, strerror(errno));
        return 0;
    }
    for (i = 0; i < n; i++) {
        char path[160], err[200], name[128] = "?";
        int fd;

        snprintf(path, sizeof(path), "%s/%s", dir, names[i]->d_name);
        free(names[i]);
        if (opened >= max) {
            continue;
        }
        /* The name filter first, so devices the keymap excludes are not even opened twice. */
        fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) {
            ldev_log("evdev: %s: %s\n", path, strerror(errno));
            continue;
        }
        if (ioctl(fd, EVIOCGNAME(sizeof(name) - 1), name) < 0) {
            snprintf(name, sizeof(name), "?");
        }
        close(fd);
        if (!ldev_keymap_device_wanted(map, name)) {
            ldev_log("evdev: %s '%s' skipped by the keymap's device filter\n", path, name);
            continue;
        }
        if (ldev_evdev_open(&out[opened], path, first_source + opened, map, 0,
                            err, sizeof(err)) == 0) {
            opened++;
        } else {
            ldev_log("%s\n", err);
        }
    }
    free(names);
    return opened;
}

static void report_lid(ldev_evdev *e, ldev_evdev_ctx *ctx, int value) {
    ldev_lid lid = value == e->map->lid_closed_value ? LDEV_LID_CLOSED : LDEV_LID_OPEN;

    if (ctx->lid != NULL) {
        ctx->lid(lid, ctx->user);
    }
}

void ldev_evdev_sync(ldev_evdev *e, ldev_evdev_ctx *ctx) {
    unsigned long keys[NLONGS(KEY_CNT)];
    unsigned long sw[NLONGS(SW_CNT)];
    int code;

    if (!e->is_device) {
        return;
    }
    memset(keys, 0, sizeof(keys));
    if (ioctl(e->fd, EVIOCGKEY(sizeof(keys)), keys) >= 0) {
        for (code = 0; code < KEY_CNT && code < LDEV_KEYMAP_CODES; code++) {
            int now = test_bit(code, keys);
            int was = ldev_tracker_raw_down(ctx->tracker, e->source, code);

            if (now != was) {
                ldev_log("evdev: %s resync code %d -> %s\n", e->path, code,
                         now ? "down" : "up");
                ldev_tracker_raw(ctx->tracker, e->source, code,
                                 ldev_keymap_lookup(e->map, code), now ? LDEV_DOWN : LDEV_UP);
            }
        }
    }
    if (e->map->lid_code >= 0 && e->map->lid_code < SW_CNT) {
        unsigned long caps[NLONGS(SW_CNT)];

        memset(caps, 0, sizeof(caps));
        memset(sw, 0, sizeof(sw));
        if (ioctl(e->fd, EVIOCGBIT(EV_SW, sizeof(caps)), caps) >= 0 &&
            test_bit(e->map->lid_code, caps) &&
            ioctl(e->fd, EVIOCGSW(sizeof(sw)), sw) >= 0) {
            report_lid(e, ctx, test_bit(e->map->lid_code, sw));
        }
    }
}

void ldev_evdev_handle(ldev_evdev *e, const struct input_event *ev, ldev_evdev_ctx *ctx) {
    if (ev->type == EV_SYN) {
        if (ev->code == SYN_DROPPED) {
            ldev_log("evdev: %s SYN_DROPPED; resyncing at the next SYN_REPORT\n", e->path);
            e->dropping = 1;
        } else if (ev->code == SYN_REPORT && e->dropping) {
            e->dropping = 0;
            ldev_evdev_sync(e, ctx);
        }
        return;
    }
    if (e->dropping) {
        return;
    }

    if (ev->type == EV_KEY) {
        ldev_key key = ldev_keymap_lookup(e->map, ev->code);

        if (ctx->log_raw) {
            ldev_log("raw %s key code %u value %d -> %s\n", e->path, ev->code, ev->value,
                     key != LDEV_KEY_NONE ? ldev_key_name(key) : "(unmapped)");
        }
        ldev_tracker_raw(ctx->tracker, e->source, ev->code, key, ev->value);
    } else if (ev->type == EV_SW) {
        if (ctx->log_raw) {
            ldev_log("raw %s switch code %u value %d%s\n", e->path, ev->code, ev->value,
                     (int) ev->code == e->map->lid_code ? " -> lid" : "");
        }
        if ((int) ev->code == e->map->lid_code) {
            report_lid(e, ctx, ev->value);
        }
    } else if (ctx->log_raw && ev->type != EV_MSC) {
        ldev_log("raw %s type %u code %u value %d\n", e->path, ev->type, ev->code, ev->value);
    }
}

int ldev_evdev_read(ldev_evdev *e, ldev_evdev_ctx *ctx) {
    struct input_event evs[32];
    ssize_t n;
    size_t i;
    /* A pipe may hand over part of a record; keep it for the next read. */
    static unsigned char partial[LDEV_INPUT_SOURCES][sizeof(struct input_event)];
    static size_t        have[LDEV_INPUT_SOURCES];
    int s = e->source;

    for (;;) {
        unsigned char *buf = (unsigned char *) evs;
        size_t got;

        memcpy(buf, partial[s], have[s]);
        n = read(e->fd, buf + have[s], sizeof(evs) - have[s]);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                return 0;
            }
            ldev_log("evdev: %s: %s\n", e->path, strerror(errno));
            return -1;
        }
        if (n == 0) {
            return -1;      /* end of a replay; a device never returns 0 */
        }
        got = have[s] + (size_t) n;
        for (i = 0; i + sizeof(struct input_event) <= got; i += sizeof(struct input_event)) {
            ldev_evdev_handle(e, (const struct input_event *) (buf + i), ctx);
        }
        have[s] = got - i;
        memcpy(partial[s], buf + i, have[s]);
        if (got < sizeof(evs)) {
            return 0;
        }
    }
}

int ldev_evdev_grab(ldev_evdev *e, int on) {
    if (!e->is_device || e->fd < 0 || e->grabbed == on) {
        return 0;
    }
    if (ioctl(e->fd, EVIOCGRAB, (void *) (long) on) < 0) {
        ldev_log("evdev: %s '%s' %s: %s\n", e->path, e->name,
                 on ? "grab" : "ungrab", strerror(errno));
        return -1;
    }
    e->grabbed = on;
    ldev_log("evdev: %s '%s' %s\n", e->path, e->name, on ? "grabbed" : "released");
    return 0;
}

void ldev_evdev_close(ldev_evdev *e, ldev_evdev_ctx *ctx) {
    if (ctx != NULL && ctx->tracker != NULL) {
        ldev_tracker_release_source(ctx->tracker, e->source);
    }
    if (e->fd >= 0) {
        close(e->fd);
    }
    e->fd = -1;
}
