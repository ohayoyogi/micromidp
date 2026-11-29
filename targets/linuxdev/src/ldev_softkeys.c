/* Nonblocking bananui soft key client. All calls run on the frontend thread. */
#include "ldev_softkeys.h"
#include "ldev_softkeys_protocol.h"
#include "ldev_dialog_protocol.h"
#include <javacall_ime_event.h>
#include <javacall_events.h>
#include <javacall_lifecycle.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

static void notify_change(ldev_softkeys *c) { c->pending_event = 1; }
static void disconnect_client(ldev_softkeys *c, long long now) {
    if (c->fd >= 0) close(c->fd);
    c->fd = -1; c->connecting = 0; c->output_len = c->output_pos = 0;
    if (c->connected) { c->connected = 0; notify_change(c); }
    c->retry_at = now + 1000;
    c->dirty = 1;
}
void ldev_softkeys_init(ldev_softkeys *c, const char *app_id) {
    const char *empty[4] = {"", "", "", ""};
    memset(c, 0, sizeof(*c)); c->fd = -1; c->foreground = 1;
    snprintf(c->app_id, sizeof(c->app_id), "%s", app_id);
    ldev_softkeys_labels_line(c->desired, sizeof(c->desired), empty);
    c->dirty = 1;
}
void ldev_softkeys_close(ldev_softkeys *c) { disconnect_client(c, 0); }
static int available(void *user) { return ((ldev_softkeys *)user)->connected; }
static void labels(void *user, const char *left, const char *right) {
    ldev_softkeys *c = user;
    const char *fields[4] = {left, right, "", ""};
    char line[4098];
    if (ldev_softkeys_labels_line(line, sizeof(line), fields) < 0) {
        /* microMIDP: an invalid or oversized command must not leave stale hints. */
        fields[0] = fields[1] = "";
        ldev_softkeys_labels_line(line, sizeof(line), fields);
    }
    if (strcmp(line, c->desired)) { strcpy(c->desired, line); c->dirty = 1; }
}
const vkvm_softkeys_backend ldev_softkeys_backend = {available, labels};
void ldev_softkeys_foreground(ldev_softkeys *c, int foreground) {
    if (c->foreground != foreground) { c->foreground = foreground; c->dirty = 1; }
}
static void connect_client(ldev_softkeys *c, long long now) {
    const char *dir = getenv("XDG_RUNTIME_DIR");
    struct sockaddr_un addr;
    int flags, n, r;
    const unsigned char *id;
    if (!dir || !*dir || !*c->app_id || !ldev_dialog_valid_utf8(c->app_id)) goto fail;
    for (id = (const unsigned char *)c->app_id; *id; ++id)
        if (*id <= 0x20 || *id == 0x7f) goto fail;
    memset(&addr, 0, sizeof(addr)); addr.sun_family = AF_UNIX;
    n = snprintf(addr.sun_path, sizeof(addr.sun_path), "%s/bananui-softkeys", dir);
    if (n < 0 || (size_t)n >= sizeof(addr.sun_path)) goto fail;
    c->fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (c->fd < 0) goto fail;
    flags = fcntl(c->fd, F_GETFL, 0);
    if (flags < 0 || fcntl(c->fd, F_SETFL, flags | O_NONBLOCK) < 0 ||
        fcntl(c->fd, F_SETFD, FD_CLOEXEC) < 0) goto fail;
    r = connect(c->fd, (struct sockaddr *)&addr, sizeof(addr));
    if (r < 0 && errno != EINPROGRESS) goto fail;
    c->connecting = r < 0;
    /* microMIDP: title must match the constant in ldev_wayland.c. */
    n = snprintf(c->output, sizeof(c->output), "hello 1 %s\ntitle microMIDP\n", c->app_id);
    if (n < 0 || (size_t)n >= sizeof(c->output)) goto fail;
    c->output_len = (size_t)n; c->output_pos = 0;
    if (!c->connecting) { c->connected = 1; notify_change(c); }
    return;
fail:
    disconnect_client(c, now);
}
int ldev_softkeys_prepare(ldev_softkeys *c, struct pollfd *pfd, long long now) {
    if (c->pending_event) {
        javacall_ime_event event;
        memset(&event, 0, JAVACALL_IME_HEADER_SIZE);
        event.event_type = JAVACALL_IME_EVENT_ID; event.kind = JAVACALL_SOFTKEYS_CHANGED;
        if (javacall_event_send((unsigned char *)&event, JAVACALL_IME_HEADER_SIZE) == JAVACALL_OK) {
            c->pending_event = 0; javanotify_inform_event(); javacall_schedule_vm_timeslice();
        }
    }
    if (c->fd < 0 && now >= c->retry_at) connect_client(c, now);
    if (c->fd < 0) return 0;
    if (!c->connecting && c->output_pos == c->output_len && c->dirty) {
        const char *line = c->foreground ? c->desired : "clear\n";
        c->output_len = strlen(line); c->output_pos = 0;
        memcpy(c->output, line, c->output_len); c->dirty = 0;
    }
    pfd->fd = c->fd;
    pfd->events = POLLIN | ((c->connecting || c->output_pos < c->output_len) ? POLLOUT : 0);
    pfd->revents = 0;
    return 1;
}
void ldev_softkeys_dispatch(ldev_softkeys *c, short events, long long now) {
    if (c->fd < 0) return;
    if (c->connecting && (events & (POLLOUT | POLLERR | POLLHUP))) {
        int error = 0; socklen_t len = sizeof(error);
        if (getsockopt(c->fd, SOL_SOCKET, SO_ERROR, &error, &len) || error) {
            disconnect_client(c, now); return;
        }
        c->connecting = 0; c->connected = 1; notify_change(c);
    }
    if (events & POLLOUT) {
        while (c->output_pos < c->output_len) {
            ssize_t n = send(c->fd, c->output + c->output_pos, c->output_len - c->output_pos, MSG_NOSIGNAL);
            if (n > 0) c->output_pos += (size_t)n;
            else if (n < 0 && errno == EINTR) continue;
            else if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) break;
            else { disconnect_client(c, now); return; }
        }
    }
    if (events & POLLIN) {
        char buf[64]; ssize_t n = recv(c->fd, buf, sizeof(buf), 0);
        if (n == 0 || (n < 0 && errno != EINTR && errno != EAGAIN && errno != EWOULDBLOCK)) {
            disconnect_client(c, now); return;
        }
    }
    if (events & (POLLERR | POLLHUP | POLLNVAL)) disconnect_client(c, now);
}
