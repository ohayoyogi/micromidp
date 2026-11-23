/* Vibration for MIDlets (javacall annunciator) and its lifecycle hooks. */
#ifndef LDEV_ANNUNCIATOR_H
#define LDEV_ANNUNCIATOR_H
#include "ldev_feedback.h"

/* mode: auto = feedbackd only (manner mode applies); evdev = direct, bypasses manner mode. */
void ldev_annunciator_configure(ldev_feedback_mode mode, const char *vibrator, const char *app_id);
void ldev_annunciator_tick(void);      /* from the main loop */
void ldev_annunciator_stop(void);      /* pause, background, display/input off */
void ldev_annunciator_shutdown(void);  /* exit, SIGTERM */
#endif
