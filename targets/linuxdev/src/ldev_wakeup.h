/* Nonblocking wakeup descriptor and monotonic deadline helpers. */
#ifndef LDEV_WAKEUP_H
#define LDEV_WAKEUP_H

typedef struct { int read_fd, write_fd, eventfd; } ldev_wakeup;
int ldev_wakeup_open(ldev_wakeup *w, int force_pipe);
void ldev_wakeup_signal(const ldev_wakeup *w);
void ldev_wakeup_drain(const ldev_wakeup *w);
void ldev_wakeup_close(ldev_wakeup *w);
/* A negative deadline means no deadline; timeout is rounded up in milliseconds. */
long long ldev_deadline_min(long long a, long long b);
int ldev_deadline_timeout(long long deadline, long long now);
#endif
