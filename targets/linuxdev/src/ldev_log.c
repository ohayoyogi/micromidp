#include "ldev_log.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

static FILE     *log_file;
static long long t0 = -1;

long long ldev_now_ms(void) {
    struct timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long) ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

void ldev_log_set_file(const char *path) {
    if (log_file != NULL) {
        fclose(log_file);
        log_file = NULL;
    }
    if (path != NULL) {
        log_file = fopen(path, "a");
    }
}

void ldev_log(const char *fmt, ...) {
    va_list ap;
    long long t;

    if (t0 < 0) {
        t0 = ldev_now_ms();
    }
    t = ldev_now_ms() - t0;

    va_start(ap, fmt);
    fprintf(stderr, "[ldev %6lld.%03lld] ", t / 1000, t % 1000);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    if (log_file != NULL) {
        va_start(ap, fmt);
        fprintf(log_file, "[ldev %6lld.%03lld] ", t / 1000, t % 1000);
        vfprintf(log_file, fmt, ap);
        va_end(ap);
        fflush(log_file);
    }
}

void ldev_notify(const char *fmt, ...) {
    va_list ap;

    fputs("[ldev] ", stdout);
    va_start(ap, fmt);
    vfprintf(stdout, fmt, ap);
    va_end(ap);
    fputc('\n', stdout);
    fflush(stdout);

    if (log_file != NULL) {
        fputs("[ldev] notify: ", log_file);
        va_start(ap, fmt);
        vfprintf(log_file, fmt, ap);
        va_end(ap);
        fputc('\n', log_file);
        fflush(log_file);
    }
}

int ldev_opt(const char *args, const char *key, char *out, size_t outlen) {
    const char *p = args;

    while (p != NULL && *p != '\0') {
        const char *end = strchr(p, ',');
        size_t len = end ? (size_t) (end - p) : strlen(p);
        const char *eq = memchr(p, '=', len);

        if (key == NULL && eq == NULL) {
            snprintf(out, outlen, "%.*s", (int) len, p);
            return 1;
        }
        if (key != NULL && eq != NULL && (size_t) (eq - p) == strlen(key) &&
            strncmp(p, key, (size_t) (eq - p)) == 0) {
            snprintf(out, outlen, "%.*s", (int) (len - (size_t) (eq - p) - 1), eq + 1);
            return 1;
        }
        p = end ? end + 1 : NULL;
    }
    return 0;
}
