/* feedbackd Haptic backend over the session bus; libdbus-1 is dlopen()ed. */
#ifndef LDEV_FEEDBACK_DBUS_H
#define LDEV_FEEDBACK_DBUS_H

typedef struct ldev_feedback_dbus ldev_feedback_dbus;

/* Returns NULL when libdbus, the session bus or feedbackd is missing. */
ldev_feedback_dbus *ldev_feedback_dbus_open(const char *app_id);
/* Queue one full-strength segment (1..10000 ms); 0 when sent. Never waits for a reply. */
int ldev_feedback_dbus_play(ldev_feedback_dbus *fb, unsigned milliseconds);
/* An empty pattern: feedbackd stops this app's vibration. */
void ldev_feedback_dbus_stop(ldev_feedback_dbus *fb);
void ldev_feedback_dbus_close(ldev_feedback_dbus *fb);

#endif
