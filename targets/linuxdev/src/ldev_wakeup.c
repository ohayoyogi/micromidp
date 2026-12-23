#include "ldev_wakeup.h"
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdint.h>
#include <unistd.h>
#ifdef __linux__
#include <sys/eventfd.h>
#endif

static int set_flags(int fd) {
    int f = fcntl(fd, F_GETFL);
    int d = fcntl(fd, F_GETFD);
    return f < 0 || d < 0 || fcntl(fd, F_SETFL, f | O_NONBLOCK) < 0 ||
           fcntl(fd, F_SETFD, d | FD_CLOEXEC) < 0 ? -1 : 0;
}
int ldev_wakeup_open(ldev_wakeup *w, int force_pipe) {
    int p[2];
    w->read_fd = w->write_fd = -1;
    w->eventfd = 0;
#ifdef __linux__
    if (!force_pipe) {
        int fd = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
        if (fd >= 0) {
            w->read_fd = w->write_fd = fd;
            w->eventfd = 1;
            return 0;
        }
    }
#else
    (void) force_pipe;
#endif
    if (pipe(p) < 0) return -1;
    if (set_flags(p[0]) || set_flags(p[1])) {
        int saved = errno;
        close(p[0]); close(p[1]); errno = saved;
        return -1;
    }
    w->read_fd = p[0]; w->write_fd = p[1];
    return 0;
}
void ldev_wakeup_signal(const ldev_wakeup *w) {
    uint64_t one = 1;
    int saved = errno;
    ssize_t n;
    do { n = write(w->write_fd, &one, w->eventfd ? sizeof(one) : 1); }
    while (n < 0 && errno == EINTR);
    /* A full fd already represents a pending wakeup. */
    errno = saved;
}
void ldev_wakeup_drain(const ldev_wakeup *w) {
    uint64_t value;
    ssize_t n;
    do { n = read(w->read_fd, &value, sizeof(value)); }
    while (n > 0 || (n < 0 && errno == EINTR));
}
void ldev_wakeup_close(ldev_wakeup *w) {
    if (w->read_fd >= 0) close(w->read_fd);
    if (w->write_fd >= 0 && w->write_fd != w->read_fd) close(w->write_fd);
    w->read_fd = w->write_fd = -1;
}
long long ldev_deadline_min(long long a, long long b) {
    if (a < 0) return b;
    if (b < 0) return a;
    return a < b ? a : b;
}
int ldev_deadline_timeout(long long deadline, long long now) {
    if (deadline < 0) return -1;
    if (deadline <= now) return 0;
    if (deadline - now > INT_MAX) return INT_MAX;
    return (int)(deadline - now);
}
