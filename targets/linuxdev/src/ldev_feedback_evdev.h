/* Linux force-feedback vibration backend. */
#ifndef LDEV_FEEDBACK_EVDEV_H
#define LDEV_FEEDBACK_EVDEV_H

#include <linux/input.h>

/* Operations are injectable so tests exercise the same upload/write path. */
typedef struct {
    int (*upload)(int fd, struct ff_effect *effect);
    int (*remove)(int fd, int effect_id);
    int (*write_event)(int fd, const struct input_event *event);
} ldev_feedback_evdev_ops;

typedef struct {
    int fd;
    int effect_id;
    const ldev_feedback_evdev_ops *ops;
} ldev_feedback_evdev;

void ldev_feedback_evdev_init(ldev_feedback_evdev *dev, int fd,
                              const ldev_feedback_evdev_ops *ops);
int ldev_feedback_evdev_open(ldev_feedback_evdev *dev, const char *path);
int ldev_feedback_evdev_play(ldev_feedback_evdev *dev, unsigned duration_ms);
void ldev_feedback_evdev_stop(ldev_feedback_evdev *dev);
void ldev_feedback_evdev_close(ldev_feedback_evdev *dev);

#endif
