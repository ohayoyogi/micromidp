#include "ldev_feedback_evdev.h"
#include <assert.h>
#include <stdio.h>

static int uploads, removes, writes, fail_upload, fail_write;
static struct ff_effect last_effect;
static struct input_event last_event;
static int upload(int fd, struct ff_effect *effect) {
    (void)fd;
    uploads++;
    last_effect = *effect;
    if (fail_upload) return -1;
    effect->id = 7;
    return 0;
}
static int remove_effect(int fd, int id) {
    (void)fd;
    assert(id == 7);
    removes++;
    return 0;
}
static int write_event(int fd, const struct input_event *event) {
    (void)fd;
    last_event = *event;
    writes++;
    return fail_write ? -1 : 0;
}
int main(void) {
    const ldev_feedback_evdev_ops ops = { upload, remove_effect, write_event };
    ldev_feedback_evdev dev;
    ldev_feedback_evdev_init(&dev, 42, &ops);
    ldev_feedback_evdev_stop(&dev);
    assert(writes == 0);
    assert(ldev_feedback_evdev_play(&dev, 1000) == 0);
    assert(uploads == 1 && last_effect.type == FF_RUMBLE);
    assert(last_effect.replay.length == 1000 && last_effect.id == -1);
    assert(last_event.type == EV_FF && last_event.code == 7 && last_event.value == 1);
    ldev_feedback_evdev_stop(&dev);
    assert(last_event.value == 0 && removes == 1 && dev.effect_id == -1);
    fail_upload = 1;
    assert(ldev_feedback_evdev_play(&dev, 1000) < 0 && dev.effect_id == -1);
    fail_upload = 0; fail_write = 1;
    assert(ldev_feedback_evdev_play(&dev, 1000) < 0 && dev.effect_id == -1);
    assert(removes == 2);
    assert(ldev_feedback_evdev_play(&dev, 10001) < 0);
    puts("feedback evdev tests passed");
    return 0;
}
