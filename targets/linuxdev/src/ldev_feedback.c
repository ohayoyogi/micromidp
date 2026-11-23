#include "ldev_feedback.h"
#include <string.h>

#define SEGMENT_MAX_MS 10000U

int ldev_feedback_parse_mode(const char *value, ldev_feedback_mode *mode) {
    if (!strcmp(value, "auto")) *mode = LDEV_FEEDBACK_AUTO;
    else if (!strcmp(value, "evdev")) *mode = LDEV_FEEDBACK_EVDEV;
    else if (!strcmp(value, "none")) *mode = LDEV_FEEDBACK_NONE;
    else return -1;
    return 0;
}
void ldev_feedback_init(ldev_feedback *feedback, const ldev_feedback_ops *ops, void *context) {
    memset(feedback, 0, sizeof(*feedback));
    feedback->ops = ops;
    feedback->context = context;
}
void ldev_feedback_stop(ldev_feedback *feedback) {
    feedback->active = 0;
    feedback->remaining_ms = 0;
    if (feedback->ops && feedback->ops->stop) feedback->ops->stop(feedback->context);
}
static int next_segment(ldev_feedback *feedback, uint64_t now_ms) {
    unsigned n = feedback->remaining_ms > SEGMENT_MAX_MS ? SEGMENT_MAX_MS : (unsigned)feedback->remaining_ms;
    if (!feedback->ops || !feedback->ops->play || feedback->ops->play(feedback->context, n) != 0) {
        ldev_feedback_stop(feedback);
        return 0;
    }
    feedback->remaining_ms -= n;
    feedback->deadline_ms = now_ms + n;
    feedback->active = 1;
    return 1;
}
int ldev_feedback_vibrate(ldev_feedback *feedback, unsigned milliseconds, uint64_t now_ms) {
    ldev_feedback_stop(feedback);
    if (!milliseconds) return 1;
    feedback->remaining_ms = milliseconds;
    return next_segment(feedback, now_ms);
}
void ldev_feedback_tick(ldev_feedback *feedback, uint64_t now_ms) {
    if (!feedback->active || now_ms < feedback->deadline_ms) return;
    if (feedback->remaining_ms) next_segment(feedback, now_ms);
    else ldev_feedback_stop(feedback);
}
int ldev_feedback_led(ldev_feedback *feedback, uint32_t rgb,
                      const unsigned *on_off_ms, unsigned count) {
    (void)feedback; (void)rgb; (void)on_off_ms; (void)count;
    return 0;
}
