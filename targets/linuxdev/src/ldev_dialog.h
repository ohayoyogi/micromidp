/* Non-blocking bananui input dialog client. */
#ifndef LDEV_DIALOG_H
#define LDEV_DIALOG_H
#include <poll.h>
#include <stddef.h>
#include "vkvm_dialog.h"

typedef struct {
    vkvm_dialog *port;
    int fd, connecting, hello, failed, pending;
    uint32_t pending_id;
    char pending_text[8193];
    char app_id[128];
    char output[16400], input[8193];
    size_t output_len, output_pos, input_len;
} ldev_dialog;

void ldev_dialog_init(ldev_dialog *client, vkvm_dialog *port, const char *app_id);
void ldev_dialog_close(ldev_dialog *client);
int ldev_dialog_poll_prepare(ldev_dialog *client, struct pollfd *pfd);
void ldev_dialog_poll_dispatch(ldev_dialog *client, short revents);
extern const vkvm_dialog_backend ldev_dialog_backend;
#endif
