/*
 * The frontend's log, and the small helpers every module needs.
 *
 * Lines go to stderr, prefixed with monotonic milliseconds, and to a file when one is set.
 * Status lines meant for whoever controls the frontend (the host UI, a test script) go to
 * stdout through ldev_notify instead, so the two streams can be read separately.
 */

#ifndef LDEV_LOG_H
#define LDEV_LOG_H

#include <stddef.h>

void ldev_log_set_file(const char *path);
void ldev_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

/** One status line on stdout, "[ldev] <text>", flushed immediately. */
void ldev_notify(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

/**
 * On SIGSEGV, SIGBUS, SIGILL, SIGFPE or SIGABRT, notify "crash signal=N (NAME)", log the
 * faulting address and registers, then die by the same signal.
 */
void ldev_log_catch_crashes(void);

/** CLOCK_MONOTONIC in milliseconds. */
long long ldev_now_ms(void);

/**
 * Look up key in a "a=1,b=2" option list.
 *
 * The first element without '=' is the positional argument and is returned for key NULL.
 * @return 1 and the value copied to out when found; 0 otherwise
 */
int ldev_opt(const char *args, const char *key, char *out, size_t outlen);

#endif /* LDEV_LOG_H */
