/* Linux FF_RUMBLE backend, deliberately used only when explicitly selected. */
#include "ldev_feedback_evdev.h"

#include <dirent.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

static int upload_effect(int fd, struct ff_effect *effect) {
    return ioctl(fd, EVIOCSFF, effect);
}
static int remove_effect(int fd, int id) { return ioctl(fd, EVIOCRMFF, id); }
static int write_event(int fd, const struct input_event *event) {
    return write(fd, event, sizeof(*event)) == sizeof(*event) ? 0 : -1;
}
static const ldev_feedback_evdev_ops system_ops = {
    upload_effect, remove_effect, write_event
};

void ldev_feedback_evdev_init(ldev_feedback_evdev *dev, int fd,
                              const ldev_feedback_evdev_ops *ops) {
    dev->fd = fd;
    dev->effect_id = -1;
    dev->ops = ops ? ops : &system_ops;
}

static int open_device(const char *path, int match_name) {
    char name[256] = "";
    unsigned long bits[(FF_MAX + 8 * sizeof(long)) / (8 * sizeof(long))];
    int fd = open(path, O_RDWR | O_CLOEXEC | O_NONBLOCK);
    if (fd < 0) return -1;
    memset(bits, 0, sizeof(bits));
    if ((match_name && (ioctl(fd, EVIOCGNAME(sizeof(name)), name) < 0 ||
                        strcmp(name, "pm8xxx_vib_ffmemless") != 0)) ||
        ioctl(fd, EVIOCGBIT(EV_FF, sizeof(bits)), bits) < 0 ||
        !(bits[FF_RUMBLE / (8 * sizeof(long))] &
          (1UL << (FF_RUMBLE % (8 * sizeof(long)))))) {
        close(fd);
        return -1;
    }
    return fd;
}

int ldev_feedback_evdev_open(ldev_feedback_evdev *dev, const char *path) {
    int fd = -1;
    if (path && *path) {
        fd = open_device(path, 0);
    } else {
        DIR *dir = opendir("/dev/input");
        struct dirent *entry;
        if (dir) {
            while ((entry = readdir(dir)) != NULL) {
                char full[512];
                if (strncmp(entry->d_name, "event", 5) != 0) continue;
                if (snprintf(full, sizeof(full), "/dev/input/%s", entry->d_name) >= (int)sizeof(full)) continue;
                fd = open_device(full, 1);
                if (fd >= 0) break;
            }
            closedir(dir);
        }
    }
    ldev_feedback_evdev_init(dev, fd, NULL);
    return fd >= 0 ? 0 : -1;
}

void ldev_feedback_evdev_stop(ldev_feedback_evdev *dev) {
    struct input_event event;
    if (dev->fd < 0 || dev->effect_id < 0) return;
    memset(&event, 0, sizeof(event));
    event.type = EV_FF;
    event.code = dev->effect_id;
    event.value = 0;
    dev->ops->write_event(dev->fd, &event);
    dev->ops->remove(dev->fd, dev->effect_id);
    dev->effect_id = -1;
}

int ldev_feedback_evdev_play(ldev_feedback_evdev *dev, unsigned duration_ms) {
    struct ff_effect effect;
    struct input_event event;
    if (dev->fd < 0 || duration_ms == 0 || duration_ms > 10000) return -1;
    ldev_feedback_evdev_stop(dev);
    memset(&effect, 0, sizeof(effect));
    effect.type = FF_RUMBLE;
    effect.id = -1;
    effect.u.rumble.strong_magnitude = 0xffff;
    effect.u.rumble.weak_magnitude = 0xffff;
    effect.replay.length = duration_ms;
    if (dev->ops->upload(dev->fd, &effect) < 0) return -1;
    dev->effect_id = effect.id;
    memset(&event, 0, sizeof(event));
    event.type = EV_FF;
    event.code = effect.id;
    event.value = 1;
    if (dev->ops->write_event(dev->fd, &event) < 0) {
        ldev_feedback_evdev_stop(dev);
        return -1;
    }
    return 0;
}

void ldev_feedback_evdev_close(ldev_feedback_evdev *dev) {
    ldev_feedback_evdev_stop(dev);
    if (dev->fd >= 0) close(dev->fd);
    dev->fd = -1;
}
