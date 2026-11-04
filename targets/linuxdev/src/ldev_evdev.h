/*
 * The evdev input backend.
 *
 *   evdev                       open every device the keymap has a use for
 *   evdev:/dev/input/event3     open that device
 *
 * Event numbers are not stable across boots or kernels, so auto-discovery is the normal
 * case: every /dev/input/event* whose name passes the keymap's `device` lines and that can
 * report at least one mapped key or the lid switch is opened. A fixed path is for
 * diagnosis.
 *
 * Per Documentation/input/event-codes: EV_KEY value 1 is press, 0 release, 2 autorepeat;
 * after SYN_DROPPED everything up to the next SYN_REPORT is discarded and the state is
 * read back with EVIOCGKEY / EVIOCGSW. The lid's initial state is read the same way when a
 * device is opened.
 *
 * With grab, a device is taken with EVIOCGRAB: its events then reach this process only, not
 * the kernel's console (a keypad's keys would otherwise also be typed on the VT) or another
 * reader. Only one process can hold the grab, so it is let go while input is off, which is
 * when a launcher takes the keypad for itself.
 *
 * A source does not need to be a device: ldev_evdev_attach_fd takes any fd that delivers
 * struct input_event records (a pipe, a recorded log), so the decoding can be tested and
 * a log captured on the device can be replayed on a PC through the same code.
 */

#ifndef LDEV_EVDEV_H
#define LDEV_EVDEV_H

#include "ldev_input.h"
#include "ldev_keymap.h"

#include <linux/input.h>
#include <stddef.h>

typedef struct {
    ldev_tracker *tracker;
    void        (*lid)(ldev_lid lid, void *user);
    void         *user;
    int           log_raw;      /* log every event with its mapping */
} ldev_evdev_ctx;

typedef struct {
    int   fd;
    int   source;
    int   is_device;            /* ioctls available */
    int   dropping;             /* inside SYN_DROPPED .. SYN_REPORT */
    int   grabbed;              /* EVIOCGRAB held */
    char  path[128];
    char  name[128];
    const ldev_keymap *map;
} ldev_evdev;

/** Open one device. Fails if it reports nothing the keymap uses, unless force is set. */
int  ldev_evdev_open(ldev_evdev *e, const char *path, int source, const ldev_keymap *map,
                     int force, char *err, size_t errlen);

/** Wrap a non-device fd delivering struct input_event records. Takes ownership. */
void ldev_evdev_attach_fd(ldev_evdev *e, int fd, const char *label, int source,
                          const ldev_keymap *map);

/**
 * Open every wanted device under dir (normally /dev/input).
 *
 * @return how many were opened into out[0..max-1], with sources first_source upwards
 */
int  ldev_evdev_discover(const char *dir, ldev_evdev *out, int max, int first_source,
                         const ldev_keymap *map);

/** Read the device's current key and lid state and reconcile the tracker with it. */
void ldev_evdev_sync(ldev_evdev *e, ldev_evdev_ctx *ctx);

/** Decode one event. */
void ldev_evdev_handle(ldev_evdev *e, const struct input_event *ev, ldev_evdev_ctx *ctx);

/**
 * Read and decode what is available.
 *
 * @return 0 normally; -1 when the source is gone (device removed, end of a replay), after
 *         which the caller closes it
 */
int  ldev_evdev_read(ldev_evdev *e, ldev_evdev_ctx *ctx);

/**
 * Take (on=1) or let go of (on=0) the device with EVIOCGRAB. Nothing to do for a source that
 * is not a device, or that is already in that state.
 *
 * @return 0, or -1 when the kernel refuses (another process holds the grab), logged
 */
int  ldev_evdev_grab(ldev_evdev *e, int on);

void ldev_evdev_close(ldev_evdev *e, ldev_evdev_ctx *ctx);

#endif /* LDEV_EVDEV_H */
