#include "ldev_wakeup.h"
#include <assert.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <pthread.h>
#include <stdio.h>

static void *signal_many(void *arg) {
    ldev_wakeup *w = arg;
    int i;
    for (i = 0; i < 100000; ++i) ldev_wakeup_signal(w);
    return NULL;
}
static void test_fd(int pipe_fallback) {
    ldev_wakeup w;
    struct pollfd p;
    pthread_t t;
    assert(ldev_wakeup_open(&w, pipe_fallback) == 0);
    assert(fcntl(w.read_fd, F_GETFL) & O_NONBLOCK);
    assert(fcntl(w.write_fd, F_GETFL) & O_NONBLOCK);
    assert(fcntl(w.read_fd, F_GETFD) & FD_CLOEXEC);
    assert(fcntl(w.write_fd, F_GETFD) & FD_CLOEXEC);
    p.fd = w.read_fd; p.events = POLLIN; p.revents = 0;
    assert(poll(&p, 1, 0) == 0);
    assert(pthread_create(&t, NULL, signal_many, &w) == 0);
    assert(pthread_join(t, NULL) == 0);
    assert(poll(&p, 1, 0) == 1);
    ldev_wakeup_drain(&w);
    assert(poll(&p, 1, 0) == 0);
    ldev_wakeup_signal(&w);
    assert(poll(&p, 1, 0) == 1);
    ldev_wakeup_drain(&w);
    ldev_wakeup_close(&w);
}
int main(void) {
    test_fd(0); test_fd(1);
    assert(ldev_deadline_min(-1, -1) == -1);
    assert(ldev_deadline_min(-1, 10) == 10);
    assert(ldev_deadline_min(20, 10) == 10);
    assert(ldev_deadline_timeout(-1, 10) == -1);
    assert(ldev_deadline_timeout(10, 10) == 0);
    assert(ldev_deadline_timeout(15, 10) == 5);
    assert(ldev_deadline_timeout((long long)INT_MAX + 20, 10) == INT_MAX);
    puts("wakeup tests passed");
    return 0;
}
