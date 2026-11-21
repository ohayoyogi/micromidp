#ifndef LDEV_SOFTKEYS_H
#define LDEV_SOFTKEYS_H
#include <poll.h>
#include <stddef.h>
#include "vkvm_softkeys.h"
typedef struct {
    int fd, connecting, connected, dirty, pending_event, foreground;
    long long retry_at;
    char app_id[128];
    char desired[4098], output[8192];
    size_t output_len, output_pos;
} ldev_softkeys;
void ldev_softkeys_init(ldev_softkeys *c, const char *app_id);
void ldev_softkeys_close(ldev_softkeys *c);
void ldev_softkeys_foreground(ldev_softkeys *c, int foreground);
int ldev_softkeys_prepare(ldev_softkeys *c, struct pollfd *pfd, long long now);
void ldev_softkeys_dispatch(ldev_softkeys *c, short events, long long now);
extern const vkvm_softkeys_backend ldev_softkeys_backend;
#endif
