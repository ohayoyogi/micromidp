/*
 * Name resolution, socket bookkeeping, and the poll that makes the asynchronous half of
 * the socket API work. Replaces javacall/implementation/stubs/midp/network.c; see
 * socket.c for how the shadowing works and why every symbol has to be here.
 */

#include "vkvm_net_posix.h"
#include "../common/vkvm_net.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <unistd.h>

/*
 * The caller's buffer size for a host name, fixed by the javacall contract rather than by
 * this host: javacall_network.h says a name buffer "should be MAX_HOST_LENGTH", and pcsl
 * defines that as 256 on every platform it ships (pcsl/network/bsd/pcsl_network_md.h:62).
 *
 * Deliberately not MAXHOSTNAMELEN, which is whatever <sys/param.h> says on the machine
 * doing the compiling -- 64 on Linux, 255 elsewhere -- and neither is what the caller
 * allocated.
 */
#define VKVM_MAX_HOST_LENGTH 256

/* ------------------------------------------------------------- the live list */

/*
 * Every open socket, so the poll can find them.
 *
 * A list rather than an array because MIDP does not say how many sockets it may want and
 * the count is small; a linear walk once per time slice over a handful of entries is not
 * worth indexing.
 */
static Socket *sockets;

Socket *vkvm_socket_alloc(void) {
    Socket *s = (Socket *) calloc(1, sizeof(Socket));

    if (s == NULL) {
        return NULL;
    }
    s->fd = -1;
    s->next = sockets;
    sockets = s;
    return s;
}

static void unlink_socket(Socket *s) {
    Socket **p = &sockets;

    while (*p != NULL) {
        if (*p == s) {
            *p = s->next;
            return;
        }
        p = &(*p)->next;
    }
}

void vkvm_socket_free(Socket *s) {
    if (s == NULL) {
        return;
    }
    unlink_socket(s);
    free(s);
}

void vkvm_socket_destroy(Socket *s) {
    if (s == NULL) {
        return;
    }
    if (s->fd >= 0) {
        close(s->fd);
        s->fd = -1;
    }
    vkvm_socket_free(s);
}

/* ------------------------------------------------------------------- helpers */

int vkvm_set_nonblocking(int fd) {
    int flags = fcntl(fd, F_GETFL, 0);

    if (flags < 0) {
        return -1;
    }
    return fcntl(fd, F_SETFL, flags | O_NONBLOCK);
}

int vkvm_socket_pending_error(int fd) {
    int err = 0;
    socklen_t len = sizeof(err);

    if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &len) != 0) {
        return errno;
    }
    return err;
}

int vkvm_socket_available(int fd) {
    int n = 0;

    if (ioctl(fd, FIONREAD, &n) != 0) {
        return 0;
    }
    return n;
}

/* ---------------------------------------------------------------- the pump */

void vkvm_net_pump(void) {
    struct pollfd fds[16];
    Socket *watched[16];
    int n = 0;
    Socket *s;
    int i;

    /*
     * Zero timeout. This runs inside the slice loop, so it must return at once -- a
     * timeout here would be a sleep taken out of the MIDlet's frame budget, and on a
     * frame-driven frontend that is a dropped frame per slice.
     */
    for (s = sockets; s != NULL && n < (int) (sizeof(fds) / sizeof(fds[0])); s = s->next) {
        short events;

        if (s->pending == VKVM_OP_NONE || s->fd < 0) {
            continue;
        }
        switch (s->pending) {
        case VKVM_OP_CONNECT:
        case VKVM_OP_WRITE:
            events = POLLOUT;
            break;
        case VKVM_OP_READ:
        case VKVM_OP_ACCEPT:
            events = POLLIN;
            break;
        default:
            continue;
        }
        fds[n].fd      = s->fd;
        fds[n].events  = events;
        fds[n].revents = 0;
        watched[n]     = s;
        n++;
    }

    if (n == 0 || poll(fds, (nfds_t) n, 0) <= 0) {
        return;
    }

    for (i = 0; i < n; i++) {
        javacall_socket_callback_type type;
        javacall_result result = JAVACALL_OK;

        if (fds[i].revents == 0) {
            continue;
        }
        s = watched[i];

        /*
         * POLLERR and POLLHUP arrive without POLLIN or POLLOUT being set, and a pending
         * operation would otherwise wait for a readiness that can never come. Report
         * them so MIDP calls _finish and learns the truth from SO_ERROR or from recv.
         */
        if ((fds[i].revents & (POLLERR | POLLNVAL)) != 0) {
            result = JAVACALL_FAIL;
        }

        switch (s->pending) {
        case VKVM_OP_CONNECT: type = JAVACALL_EVENT_SOCKET_OPEN_COMPLETED; break;
        case VKVM_OP_READ:    type = JAVACALL_EVENT_SOCKET_RECEIVE;        break;
        case VKVM_OP_WRITE:   type = JAVACALL_EVENT_SOCKET_SEND;           break;
        case VKVM_OP_ACCEPT:  type = JAVACALL_EVENT_SOCKET_RECEIVE;        break;
        default:              continue;
        }

        /*
         * Cleared before the notification, not after. MIDP may call _finish from inside
         * the event it is about to receive, and _finish sets `pending` again if the
         * operation still cannot complete; clearing afterwards would undo that and the
         * socket would never be polled again.
         */
        s->pending = VKVM_OP_NONE;
        javanotify_socket_event(type, (javacall_handle) s, result);
    }
}

/* -------------------------------------------------------- init and shutdown */

javacall_result javacall_network_init_start(void) {
    vkvm_net_set_pump(vkvm_net_pump);
    return JAVACALL_OK;
}

javacall_result javacall_network_init_finish(void) {
    return JAVACALL_OK;
}

javacall_result javacall_network_finalize_start(void) {
    /*
     * Close what is still open. MIDP closes its own sockets, but a suite killed mid
     * transfer does not, and the descriptors would outlive the VM in a frontend that
     * keeps running -- the libretro core loads one MIDlet after another in one process.
     */
    while (sockets != NULL) {
        vkvm_socket_destroy(sockets);
    }
    vkvm_net_set_pump(NULL);
    return JAVACALL_OK;
}

javacall_result javacall_network_finalize_finish(void) {
    return JAVACALL_OK;
}

/* ------------------------------------------------------------- name lookup */

/*
 * Synchronous, and that is a deliberate limitation rather than an oversight.
 *
 * getaddrinfo() blocks, and a blocking call in here stops every Java thread because CLDC
 * HI schedules them inside one OS thread. For a literal address -- which is what
 * micromidp's own tests use -- it returns without touching the network. For a real name
 * it consults /etc/hosts and then DNS, and the VM stops for as long as that takes.
 *
 * The asynchronous alternative is getaddrinfo_a() or a resolver thread, and both are a
 * larger change than #78 needs: the thread could not post the completion event itself
 * (the event queue has no locking, see vkvm_net.h), so it would need a result slot the
 * pump polls. Worth doing before this is relied on over a slow link; not worth doing to
 * make the first connection work.
 */
javacall_result javacall_network_gethostbyname_start(char *hostname,
                                                     unsigned char *pAddress, int maxLen,
                                                     int *pLen, javacall_handle *pHandle,
                                                     void **pContext) {
    struct addrinfo hints;
    struct addrinfo *res = NULL;
    struct sockaddr_in *in;

    if (pHandle != NULL) {
        *pHandle = NULL;
    }
    if (pContext != NULL) {
        *pContext = NULL;
    }
    if (hostname == NULL || pAddress == NULL || pLen == NULL || maxLen < 4) {
        return JAVACALL_FAIL;
    }

    memset(&hints, 0, sizeof(hints));
    hints.ai_family   = AF_INET;      /* MIDP's address buffer is four bytes */
    hints.ai_socktype = SOCK_STREAM;

    if (getaddrinfo(hostname, NULL, &hints, &res) != 0 || res == NULL) {
        if (res != NULL) {
            freeaddrinfo(res);
        }
        return JAVACALL_FAIL;
    }

    in = (struct sockaddr_in *) res->ai_addr;
    memcpy(pAddress, &in->sin_addr.s_addr, 4);
    *pLen = 4;
    freeaddrinfo(res);
    return JAVACALL_OK;
}

javacall_result javacall_network_gethostbyname_finish(unsigned char *pAddress, int maxLen,
                                                      int *pLen, javacall_handle handle,
                                                      void *context) {
    (void) pAddress;
    (void) maxLen;
    (void) pLen;
    (void) handle;
    (void) context;
    /* Never reached: the start above never answers WOULD_BLOCK. */
    return JAVACALL_FAIL;
}

javacall_result javacall_network_gethostbyaddr_start(int ipn, char *hostname,
                                                     javacall_handle *pHandle,
                                                     void **pContext) {
    struct sockaddr_in addr;

    if (pHandle != NULL) {
        *pHandle = NULL;
    }
    if (pContext != NULL) {
        *pContext = NULL;
    }
    if (hostname == NULL) {
        return JAVACALL_FAIL;
    }

    memset(&addr, 0, sizeof(addr));
    addr.sin_family      = AF_INET;
    addr.sin_addr.s_addr = (in_addr_t) ipn;

    /* MAXHOSTNAMELEN is what MIDP sizes the caller's buffer to. */
    if (getnameinfo((struct sockaddr *) &addr, sizeof(addr),
                    hostname, VKVM_MAX_HOST_LENGTH, NULL, 0, 0) != 0) {
        return JAVACALL_FAIL;
    }
    return JAVACALL_OK;
}

javacall_result javacall_network_gethostbyaddr_finish(int ipn, char *hostname,
                                                      javacall_handle *pHandle,
                                                      void *context) {
    (void) ipn;
    (void) hostname;
    (void) pHandle;
    (void) context;
    return JAVACALL_FAIL;
}

/* ----------------------------------------------------------------- enquiry */

javacall_result javacall_socket_getlocaladdr(javacall_handle handle, char *pAddress) {
    Socket *s = (Socket *) handle;
    struct sockaddr_in addr;
    socklen_t len = sizeof(addr);

    if (s == NULL || pAddress == NULL ||
        getsockname(s->fd, (struct sockaddr *) &addr, &len) != 0) {
        return JAVACALL_FAIL;
    }
    return (inet_ntop(AF_INET, &addr.sin_addr, pAddress, INET_ADDRSTRLEN) != NULL)
        ? JAVACALL_OK : JAVACALL_FAIL;
}

javacall_result javacall_socket_getremoteaddr(javacall_handle handle, char *pAddress) {
    Socket *s = (Socket *) handle;
    struct sockaddr_in addr;
    socklen_t len = sizeof(addr);

    if (s == NULL || pAddress == NULL ||
        getpeername(s->fd, (struct sockaddr *) &addr, &len) != 0) {
        return JAVACALL_FAIL;
    }
    return (inet_ntop(AF_INET, &addr.sin_addr, pAddress, INET_ADDRSTRLEN) != NULL)
        ? JAVACALL_OK : JAVACALL_FAIL;
}

javacall_result javacall_socket_getlocalport(javacall_handle handle, int *pPortNumber) {
    Socket *s = (Socket *) handle;
    struct sockaddr_in addr;
    socklen_t len = sizeof(addr);

    if (s == NULL || pPortNumber == NULL ||
        getsockname(s->fd, (struct sockaddr *) &addr, &len) != 0) {
        return JAVACALL_FAIL;
    }
    *pPortNumber = ntohs(addr.sin_port);
    return JAVACALL_OK;
}

javacall_result javacall_socket_getremoteport(javacall_handle handle, int *pPortNumber) {
    Socket *s = (Socket *) handle;
    struct sockaddr_in addr;
    socklen_t len = sizeof(addr);

    if (s == NULL || pPortNumber == NULL ||
        getpeername(s->fd, (struct sockaddr *) &addr, &len) != 0) {
        return JAVACALL_FAIL;
    }
    *pPortNumber = ntohs(addr.sin_port);
    return JAVACALL_OK;
}

int javacall_network_error(javacall_handle handle) {
    Socket *s = (Socket *) handle;

    return (s == NULL) ? 0 : s->last_errno;
}

javacall_result javacall_network_get_local_host_name(char *pLocalHost) {
    if (pLocalHost == NULL) {
        return JAVACALL_FAIL;
    }
    return (gethostname(pLocalHost, VKVM_MAX_HOST_LENGTH) == 0) ? JAVACALL_OK : JAVACALL_FAIL;
}

javacall_result javacall_network_get_local_ip_address_as_string(char *pLocalIPAddress) {
    /*
     * Which address is "the" local one has no answer on a host with several interfaces,
     * and MIDP only uses this for informational purposes. Asking a connected UDP socket
     * what source address the routing table would choose is the usual way to get a
     * useful answer without enumerating interfaces; no packet is sent.
     */
    int fd;
    struct sockaddr_in remote;
    struct sockaddr_in local;
    socklen_t len = sizeof(local);
    javacall_result result = JAVACALL_FAIL;

    if (pLocalIPAddress == NULL) {
        return JAVACALL_FAIL;
    }
    fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) {
        return JAVACALL_FAIL;
    }

    memset(&remote, 0, sizeof(remote));
    remote.sin_family      = AF_INET;
    remote.sin_port        = htons(53);
    remote.sin_addr.s_addr = inet_addr("192.0.2.1");   /* TEST-NET-1, never routed */

    if (connect(fd, (struct sockaddr *) &remote, sizeof(remote)) == 0 &&
        getsockname(fd, (struct sockaddr *) &local, &len) == 0 &&
        inet_ntop(AF_INET, &local.sin_addr, pLocalIPAddress, INET_ADDRSTRLEN) != NULL) {
        result = JAVACALL_OK;
    }
    close(fd);
    return result;
}

javacall_result javacall_network_get_http_proxy(char *pHttpProxy, char *pHttpsProxy) {
    /*
     * Not supported rather than "no proxy": MIDP reads a proxy from here and would use an
     * empty string as a host name. The environment variables are not consulted because
     * MIDP's http stack cannot speak to a proxy anyway.
     */
    (void) pHttpProxy;
    (void) pHttpsProxy;
    return JAVACALL_FAIL;
}

/* ------------------------------------------------------------ socket options */

javacall_result javacall_network_getsockopt(javacall_handle handle,
                                            javacall_socket_option flag, int *pOptval) {
    Socket *s = (Socket *) handle;
    int level = SOL_SOCKET;
    int name;
    socklen_t len = sizeof(int);
    struct linger lin;

    if (s == NULL || pOptval == NULL) {
        return JAVACALL_FAIL;
    }
    switch (flag) {
    case JAVACALL_SOCK_DELAY:
        /*
         * Inverted on purpose. MIDP's DELAY means "delay is on", the socket option is
         * TCP_NODELAY which means the opposite, and reporting it unflipped tells a MIDlet
         * that Nagle is off when it is on.
         */
        level = IPPROTO_TCP;
        name  = TCP_NODELAY;
        if (getsockopt(s->fd, level, name, pOptval, &len) != 0) {
            return JAVACALL_FAIL;
        }
        *pOptval = !*pOptval;
        return JAVACALL_OK;
    case JAVACALL_SOCK_LINGER:
        len = sizeof(lin);
        if (getsockopt(s->fd, SOL_SOCKET, SO_LINGER, &lin, &len) != 0) {
            return JAVACALL_FAIL;
        }
        *pOptval = lin.l_onoff ? lin.l_linger : 0;
        return JAVACALL_OK;
    case JAVACALL_SOCK_KEEPALIVE: name = SO_KEEPALIVE; break;
    case JAVACALL_SOCK_RCVBUF:    name = SO_RCVBUF;    break;
    case JAVACALL_SOCK_SNDBUF:    name = SO_SNDBUF;    break;
    default:
        return JAVACALL_FAIL;
    }
    return (getsockopt(s->fd, level, name, pOptval, &len) == 0)
        ? JAVACALL_OK : JAVACALL_FAIL;
}

javacall_result javacall_network_setsockopt(javacall_handle handle,
                                            javacall_socket_option flag, int optval) {
    Socket *s = (Socket *) handle;
    int level = SOL_SOCKET;
    int name;
    int value = optval;
    struct linger lin;

    if (s == NULL) {
        return JAVACALL_FAIL;
    }
    switch (flag) {
    case JAVACALL_SOCK_DELAY:
        level = IPPROTO_TCP;
        name  = TCP_NODELAY;
        value = !optval;                      /* see the note in getsockopt */
        break;
    case JAVACALL_SOCK_LINGER:
        lin.l_onoff  = (optval > 0);
        lin.l_linger = optval;
        return (setsockopt(s->fd, SOL_SOCKET, SO_LINGER, &lin, sizeof(lin)) == 0)
            ? JAVACALL_OK : JAVACALL_FAIL;
    case JAVACALL_SOCK_KEEPALIVE: name = SO_KEEPALIVE; break;
    case JAVACALL_SOCK_RCVBUF:    name = SO_RCVBUF;    break;
    case JAVACALL_SOCK_SNDBUF:    name = SO_SNDBUF;    break;
    default:
        return JAVACALL_FAIL;
    }
    return (setsockopt(s->fd, level, name, &value, sizeof(value)) == 0)
        ? JAVACALL_OK : JAVACALL_FAIL;
}

/* ------------------------------------------------------------------- misc */

javacall_result javacall_server_socket_set_notifier(javacall_handle handle,
                                                    javacall_bool set) {
    Socket *s = (Socket *) handle;

    if (s == NULL) {
        return JAVACALL_FAIL;
    }
    /*
     * "Tell me when a client arrives." Expressed here as a pending accept, which is what
     * the pump already knows how to watch for.
     */
    s->pending = (set == JAVACALL_TRUE) ? VKVM_OP_ACCEPT : VKVM_OP_NONE;
    return JAVACALL_OK;
}

char *javacall_inet_ntoa(void *address) {
    /*
     * inet_ntoa's own static buffer, kept here because the caller does not free the
     * result and MIDP copies it before the next call. Not reentrant, like the original.
     */
    static char text[INET_ADDRSTRLEN];
    struct in_addr in;

    if (address == NULL) {
        return NULL;
    }
    memcpy(&in.s_addr, address, 4);
    if (inet_ntop(AF_INET, &in, text, sizeof(text)) == NULL) {
        return NULL;
    }
    return text;
}
