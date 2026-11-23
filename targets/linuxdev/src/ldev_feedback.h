/* Feedback policy and finite vibration scheduling, independent of transport. */
#ifndef LDEV_FEEDBACK_H
#define LDEV_FEEDBACK_H
#include <stdint.h>

typedef enum {
    LDEV_FEEDBACK_AUTO, LDEV_FEEDBACK_EVDEV, LDEV_FEEDBACK_NONE
} ldev_feedback_mode;

typedef struct {
    /* A successful play means the backend accepted this finite segment. */
    int (*play)(void *context, unsigned milliseconds);
    void (*stop)(void *context);
} ldev_feedback_ops;

typedef struct {
    const ldev_feedback_ops *ops;
    void *context;
    uint64_t remaining_ms;
    uint64_t deadline_ms;
    int active;
} ldev_feedback;

int ldev_feedback_parse_mode(const char *value, ldev_feedback_mode *mode);
void ldev_feedback_init(ldev_feedback *feedback, const ldev_feedback_ops *ops, void *context);
int ldev_feedback_vibrate(ldev_feedback *feedback, unsigned milliseconds, uint64_t now_ms);
void ldev_feedback_tick(ldev_feedback *feedback, uint64_t now_ms);
void ldev_feedback_stop(ldev_feedback *feedback);
/* Reserved for an eventual system LED API; no LED is controlled today. */
int ldev_feedback_led(ldev_feedback *feedback, uint32_t rgb,
                      const unsigned *on_off_ms, unsigned count);
#endif
