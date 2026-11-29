#include "ldev_feedback.h"
#include <assert.h>
#include <stdio.h>

typedef struct { unsigned segments[4]; int plays, stops, fail; } fake;
static int play(void *p, unsigned ms) {
    fake *f = p;
    f->segments[f->plays++] = ms;
    return f->fail ? -1 : 0;
}
static void stop(void *p) { ((fake *)p)->stops++; }
int main(void) {
    const ldev_feedback_ops ops = {play, stop};
    ldev_feedback f;
    ldev_feedback_mode mode;
    fake backend = {{0}, 0, 0, 0};
    assert(ldev_feedback_parse_mode("auto", &mode) == 0 && mode == LDEV_FEEDBACK_AUTO);
    assert(ldev_feedback_parse_mode("evdev", &mode) == 0 && mode == LDEV_FEEDBACK_EVDEV);
    assert(ldev_feedback_parse_mode("none", &mode) == 0 && mode == LDEV_FEEDBACK_NONE);
    assert(ldev_feedback_parse_mode("invalid", &mode) < 0);
    ldev_feedback_init(&f, NULL, NULL);
    assert(!ldev_feedback_vibrate(&f, 1000, 0));
    assert(ldev_feedback_vibrate(&f, 0, 0));
    ldev_feedback_init(&f, &ops, &backend);
    assert(ldev_feedback_vibrate(&f, 15000, 100));
    assert(backend.plays == 1 && backend.segments[0] == 10000);
    ldev_feedback_tick(&f, 10099);
    assert(backend.plays == 1);
    ldev_feedback_tick(&f, 10100);
    assert(backend.plays == 2 && backend.segments[1] == 5000);
    ldev_feedback_stop(&f);
    ldev_feedback_tick(&f, 16000);
    assert(backend.plays == 2 && !f.active);
    assert(ldev_feedback_vibrate(&f, 15000, 20000));
    ldev_feedback_tick(&f, 36000);
    assert(backend.plays == 3 && !f.active);
    backend.fail = 1;
    assert(!ldev_feedback_vibrate(&f, 1, 0));
    assert(ldev_feedback_vibrate(&f, 0, 0));
    puts("feedback scheduler tests passed");
    return 0;
}
