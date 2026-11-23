/*
 * javacall annunciator for linuxdev: Display.vibrate() through feedbackd (default) or, when
 * explicitly chosen, the evdev FF device. Replaces the javacall stub object as a whole, so it
 * defines every function of that file.
 *
 * MIDP's DisplayDeviceAccess keeps the duration: it calls vibrate(TRUE), then vibrate(FALSE)
 * from a Java timer. We keep the motor running in <=10 s segments (feedbackd's cap) until the
 * stop, with a safety limit so a lost stop cannot run it forever. Everything runs on the main
 * thread (VM slices and the main loop share it).
 */
#include "ldev_annunciator.h"
#include "ldev_feedback.h"
#include "ldev_feedback_dbus.h"
#include "ldev_feedback_evdev.h"
#include "ldev_log.h"

#include <javacall_annunciator.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#define SAFETY_MS (60U * 1000U)

static ldev_feedback sched;
static ldev_feedback_dbus *bus;
static ldev_feedback_evdev evdev = { -1, -1, NULL };
static int backend;           /* 0 none, 1 feedbackd, 2 evdev */
static ldev_feedback_mode mode = LDEV_FEEDBACK_AUTO;
static char vibrator_path[256];
static char app_id[128] = "org.bananui.Micromidp";
static int opened;

static uint64_t now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t) ts.tv_sec * 1000U + (uint64_t) ts.tv_nsec / 1000000U;
}

static int play(void *ctx, unsigned ms) {
    (void) ctx;
    if (backend == 1) return ldev_feedback_dbus_play(bus, ms);
    if (backend == 2) return ldev_feedback_evdev_play(&evdev, ms);
    return -1;
}

static void stop(void *ctx) {
    (void) ctx;
    if (backend == 1) ldev_feedback_dbus_stop(bus);
    else if (backend == 2) ldev_feedback_evdev_stop(&evdev);
}

static const ldev_feedback_ops ops = { play, stop };

void ldev_annunciator_configure(ldev_feedback_mode m, const char *vibrator, const char *id) {
    mode = m;
    snprintf(vibrator_path, sizeof(vibrator_path), "%s", vibrator ? vibrator : "");
    if (id && *id) snprintf(app_id, sizeof(app_id), "%s", id);
}

/* Opened lazily on the first vibrate, so a later-started feedbackd is still found. */
static int ensure_open(void) {
    if (opened && backend) return 1;
    opened = 1;
    ldev_feedback_init(&sched, &ops, NULL);
    if (mode == LDEV_FEEDBACK_AUTO) {
        bus = ldev_feedback_dbus_open(app_id);
        backend = bus ? 1 : 0;
        if (!bus) opened = 0;  /* try again next time */
    } else if (mode == LDEV_FEEDBACK_EVDEV) {
        backend = ldev_feedback_evdev_open(&evdev, vibrator_path) == 0 ? 2 : 0;
    }
    if (backend) ldev_log("feedback: vibration via %s\n", backend == 1 ? "feedbackd" : "evdev");
    return backend != 0;
}

long long ldev_annunciator_deadline(void) {
    return backend && sched.active ? (long long) sched.deadline_ms : -1;
}

void ldev_annunciator_tick(void) {
    if (backend) ldev_feedback_tick(&sched, now_ms());
}

void ldev_annunciator_stop(void) {
    if (backend && sched.active) ldev_feedback_stop(&sched);
}

void ldev_annunciator_shutdown(void) {
    ldev_annunciator_stop();
    if (bus) ldev_feedback_dbus_close(bus);
    if (evdev.fd >= 0) ldev_feedback_evdev_close(&evdev);
    bus = NULL;
    backend = 0;
    opened = 0;
}

javacall_result javacall_annunciator_vibrate(javacall_bool enableVibrate) {
    if (mode == LDEV_FEEDBACK_NONE || !ensure_open()) return JAVACALL_FAIL;
    if (!enableVibrate) {
        /* A stop always succeeds, so it never hides an available vibrator. */
        ldev_feedback_stop(&sched);
        return JAVACALL_OK;
    }
    return ldev_feedback_vibrate(&sched, SAFETY_MS, now_ms()) ? JAVACALL_OK : JAVACALL_FAIL;
}

/* The display backlight belongs to the shell's power policy: not ours to flash. */
javacall_result javacall_annunciator_flash_backlight(javacall_bool enableBrightBack) {
    (void) enableBrightBack;
    return JAVACALL_FAIL;
}

javacall_result javacall_annunciator_display_trusted_icon(javacall_bool enable) {
    (void) enable;
    return JAVACALL_FAIL;
}

javacall_result javacall_annunciator_display_network_icon(javacall_bool enable) {
    (void) enable;
    return JAVACALL_FAIL;
}

javacall_result javacall_annunciator_display_home_icon(javacall_bool enable) {
    (void) enable;
    return JAVACALL_FAIL;
}

javacall_result javacall_annunciator_play_audible_tone(javacall_audible_tone_type soundType) {
    (void) soundType;
    return JAVACALL_FAIL;
}

javacall_result javacall_play_tactile_feedback(javacall_tactile_type type) {
    (void) type;
    return JAVACALL_FAIL;
}
