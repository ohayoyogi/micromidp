/* Non-blocking bananui input dialog client. */
#include "ldev_dialog.h"
#include "ldev_dialog_protocol.h"
#include <errno.h>
#include <fcntl.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

static void disconnect_client(ldev_dialog *c) {
    if (c->fd >= 0) close(c->fd);
    c->fd = -1;
    c->connecting = c->hello = 0;
    c->input_len = c->output_len = c->output_pos = 0;
    if (c->port->active && !c->pending) c->failed = 1;
}
void ldev_dialog_init(ldev_dialog *c, vkvm_dialog *port, const char *app_id) {
    memset(c, 0, sizeof(*c));
    c->fd = -1;
    c->port = port;
    snprintf(c->app_id, sizeof(c->app_id), "%s", app_id);
}
void ldev_dialog_close(ldev_dialog *c) {
    disconnect_client(c);
    c->failed = c->pending = 0;
}
static int enqueue(ldev_dialog *c, const char *line, size_t n) {
    if (c->output_pos) {
        memmove(c->output, c->output + c->output_pos, c->output_len - c->output_pos);
        c->output_len -= c->output_pos;
        c->output_pos = 0;
    }
    if (n > sizeof(c->output) - c->output_len) return -1;
    memcpy(c->output + c->output_len, line, n);
    c->output_len += n;
    return 0;
}
static int connect_client(ldev_dialog *c) {
    const char *dir = getenv("XDG_RUNTIME_DIR");
    struct sockaddr_un addr;
    int flags, r;
    char hello[160];
    if (!dir || !*dir || strpbrk(c->app_id, " \t\r\n")) return -1;
    memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    r = snprintf(addr.sun_path, sizeof(addr.sun_path), "%s/bananui-input-dialog", dir);
    if (r < 0 || (size_t)r >= sizeof(addr.sun_path)) return -1;
    c->fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (c->fd < 0) return -1;
    flags = fcntl(c->fd, F_GETFL, 0);
    if (flags < 0 || fcntl(c->fd, F_SETFL, flags | O_NONBLOCK) < 0 ||
        fcntl(c->fd, F_SETFD, FD_CLOEXEC) < 0) goto fail;
    r = connect(c->fd, (struct sockaddr *)&addr, sizeof(addr));
    if (r < 0 && errno != EINPROGRESS) goto fail;
    c->connecting = r < 0;
    r = snprintf(hello, sizeof(hello), "hello 1 %s\n", c->app_id);
    if (r < 0 || (size_t)r >= sizeof(hello) || enqueue(c, hello, (size_t)r)) goto fail;
    return 0;
fail:
    disconnect_client(c);
    return -1;
}
static int request(void *user, uint32_t id, int constraints, unsigned max_size,
                   const char *label, const char *text) {
    ldev_dialog *c = user;
    char line[8193];
    int n = ldev_dialog_edit_line(line, sizeof(line), id, constraints, max_size, label, text);
    if (n < 0 || c->failed) return -1;
    if (c->fd < 0 && connect_client(c)) return -1;
    if (enqueue(c, line, (size_t)n)) { disconnect_client(c); return -1; }
    return 0;
}
static void cancel(void *user, uint32_t id) {
    ldev_dialog *c = user;
    char line[40];
    int n = snprintf(line, sizeof(line), "cancel %u\n", (unsigned)id);
    if (c->fd >= 0 && (n < 0 || enqueue(c, line, (size_t)n))) disconnect_client(c);
}
static int available(void *user) {
    ldev_dialog *c = user;
    const char *dir = getenv("XDG_RUNTIME_DIR");
    char path[sizeof(((struct sockaddr_un *)0)->sun_path)];
    int n;
    if (c->fd >= 0) return 1;
    if (!dir || !*dir) return 0;
    n = snprintf(path, sizeof(path), "%s/bananui-input-dialog", dir);
    return n > 0 && (size_t)n < sizeof(path) && access(path, F_OK) == 0;
}
const vkvm_dialog_backend ldev_dialog_backend = { request, cancel, available };

/* Decode only the three escapes defined by the protocol. */
static int unescape(char *s) {
    char *out = s;
    while (*s) {
        if (*s == '\\') {
            ++s;
            if (*s == 'n') *out++ = '\n';
            else if (*s == 't') *out++ = '\t';
            else if (*s == '\\') *out++ = '\\';
            else return -1;
            ++s;
        } else *out++ = *s++;
    }
    *out = 0;
    return 0;
}
static void line_received(ldev_dialog *c, char *line) {
    unsigned long id;
    char *end, *body;
    if (strcmp(line, "hello 1") == 0) { c->hello = 1; return; }
    if (!c->hello) return;
    if (!strncmp(line, "done ", 5)) body = line + 5;
    else if (!strncmp(line, "cancelled ", 10)) body = line + 10;
    else if (!strncmp(line, "busy ", 5)) body = line + 5;
    else if (!strncmp(line, "err ", 4)) body = line + 4;
    else return;
    if (*body < '0' || *body > '9') return;
    errno = 0;
    id = strtoul(body, &end, 10);
    if (errno || id > UINT32_MAX || !id) return;
    if (!strncmp(line, "done ", 5)) {
        if (c->pending && c->pending_id == id) return;
        if (*end != '\t' || unescape(end + 1) || !ldev_dialog_valid_utf8(end + 1)) {
            disconnect_client(c);
            return;
        }
        if (vkvm_dialog_complete(c->port, (uint32_t)id, end + 1) && c->port->active == id) {
            /* microMIDP: retain a confirmed edit if the MIDP event queue is full. */
            snprintf(c->pending_text, sizeof(c->pending_text), "%s", end + 1);
            c->pending_id = (uint32_t)id;
            c->pending = 1;
        }
    } else if ((*end == 0 || (!strncmp(line, "err ", 4) && *end == ' ')) &&
               vkvm_dialog_complete(c->port, (uint32_t)id, NULL) && c->port->active == id) {
        disconnect_client(c);
    }
}
int ldev_dialog_poll_prepare(ldev_dialog *c, struct pollfd *pfd) {
    if (c->pending && c->port->active != c->pending_id) c->pending = 0;
    if (c->pending && vkvm_dialog_complete(c->port, c->pending_id, c->pending_text) == 0)
        c->pending = 0;
    if (c->failed && c->port->active &&
        vkvm_dialog_complete(c->port, c->port->active, NULL) == 0) c->failed = 0;
    if (c->failed && !c->port->active) c->failed = 0;
    if (c->fd < 0) return 0;
    pfd->fd = c->fd;
    pfd->events = POLLIN | ((c->connecting || c->output_pos < c->output_len) ? POLLOUT : 0);
    pfd->revents = 0;
    return 1;
}
void ldev_dialog_poll_dispatch(ldev_dialog *c, short revents) {
    if (c->fd < 0) return;
    if (c->connecting && (revents & (POLLOUT | POLLERR | POLLHUP))) {
        int error = 0; socklen_t len = sizeof(error);
        if (getsockopt(c->fd, SOL_SOCKET, SO_ERROR, &error, &len) || error) {
            disconnect_client(c); return;
        }
        c->connecting = 0;
    }
    if (revents & POLLOUT) {
        while (c->output_pos < c->output_len) {
            ssize_t n = send(c->fd, c->output + c->output_pos, c->output_len - c->output_pos, MSG_NOSIGNAL);
            if (n > 0) c->output_pos += (size_t)n;
            else if (n < 0 && errno == EINTR) continue;
            else if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) break;
            else { disconnect_client(c); return; }
        }
        if (c->output_pos == c->output_len) c->output_pos = c->output_len = 0;
    }
    if (revents & POLLIN) {
        char buf[1024]; ssize_t n;
        while ((n = recv(c->fd, buf, sizeof(buf), 0)) > 0) {
            ssize_t i;
            for (i = 0; i < n; ++i) {
                if (buf[i] == '\n') {
                    c->input[c->input_len] = 0;
                    line_received(c, c->input);
                    c->input_len = 0;
                    if (c->fd < 0) return;
                } else if (!buf[i] || c->input_len >= 8191) {
                    disconnect_client(c); return;
                } else c->input[c->input_len++] = buf[i];
            }
        }
        if (n == 0 || (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)) {
            disconnect_client(c); return;
        }
    }
    if (revents & (POLLERR | POLLHUP | POLLNVAL)) disconnect_client(c);
}
