/*
 * Name resolution, socket bookkeeping, and the poll that makes the asynchronous half of
 * the socket API work. Replaces javacall/implementation/stubs/midp/network.c; see
 * socket.c for how the shadowing works and why every symbol has to be here.
 */

#include "vkvm_net_posix.h"
#include "../common/vkvm_net.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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

/* ----------------------------------------------------------------- tracing */

static int trace_on = -1;

void vkvm_net_trace(const char *fmt, ...) {
    va_list ap;

    if (trace_on < 0) {
        const char *v = getenv("VKVM_NET_TRACE");
        trace_on = (v != NULL && v[0] == '1');
    }
    if (!trace_on) {
        return;
    }
    fprintf(stderr, "[net] ");
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fputc('\n', stderr);
    fflush(stderr);
}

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

/*
 * Closed, but not freed.
 *
 * MIDP HANDS A CLOSED HANDLE BACK. javacall_socket_close_start answers OK, which means
 * the socket is gone, and MIDP still calls read on it afterwards -- seen in the trace as
 * a read_start on a descriptor that close had just released. Freeing the Socket there
 * made that a use-after-free, and its symptom was not a crash: the read wrote
 * `pending` into freed memory, so the poll never saw the request and the MIDlet waited
 * for an event nobody would ever post. The socket had data sitting in its receive queue
 * the whole time, and where it stopped moved from run to run.
 *
 * So a closed socket keeps its struct, with fd = -1 to make every later call fail
 * honestly instead of touching a descriptor that now belongs to someone else. The structs
 * are freed together in javacall_network_finalize_start. That holds about fifty bytes per
 * connection for the life of a VM, which is the price of not guessing when MIDP is done
 * with a handle -- javacall has no call that says so.
 */
void vkvm_socket_destroy(Socket *s) {
    if (s == NULL) {
        return;
    }
    /*
     * A lookup may still be running on its own thread, with a pointer to the Resolve this
     * token owns. Freeing it here would hand that thread a dangling write. Hand ownership
     * over instead; see vkvm_resolve_release.
     */
    if (s->resolve != NULL) {
        vkvm_resolve_release(s->resolve);
        s->resolve = NULL;
    }
    if (s->fd >= 0) {
        vkvm_sock_close(s->fd);
        s->fd = -1;
    }
    s->pending = VKVM_OP_NONE;
    s->connected = 0;
    s->closed = 1;
    /* Stays on the live list: see above. Freed by javacall_network_finalize_start. */
}

/* --------------------------------------------------------- the resolver */

/*
 * WHY THERE IS A THREAD HERE AFTER ALL, AND WHY IT STILL DOES NOT POST EVENTS
 *
 * getaddrinfo() blocks and has no non-blocking form worth using. Calling it on the VM
 * thread stops every Java thread, because CLDC HI schedules them all inside one OS
 * thread -- so a name lookup froze the MIDlet's screen for as long as DNS took.
 *
 * The javacall API is built for this: javacall_network_gethostbyname_start documents
 * pHandle and pContext as "set only when this function returns JAVACALL_WOULD_BLOCK",
 * and JAVACALL_EVENT_NETWORK_GETHOSTBYNAME_COMPLETED exists for nothing else.
 *
 * The thread does the lookup and NOTHING ELSE. It never calls javanotify_socket_event:
 * javacall_event_send() writes a shared array and two counters with no locking at all
 * (share/events/events_slave_mode.c), so posting from here would corrupt the queue. It
 * writes a result slot under a mutex, and the pump -- already running on the VM thread
 * once per slice -- notices and posts the event. That split is the whole design.
 */

static void resolve_destroy(Resolve *r) {
    pthread_mutex_destroy(&r->lock);
    free(r);
}

/*
 * Called by the VM thread when it no longer wants the answer. Frees the Resolve if the
 * thread has finished with it, and otherwise leaves it to the thread.
 */
void vkvm_resolve_release(Resolve *r) {
    int finished;

    if (r == NULL) {
        return;
    }
    pthread_mutex_lock(&r->lock);
    finished = r->done;
    if (!finished) {
        r->abandoned = 1;
    }
    pthread_mutex_unlock(&r->lock);

    if (finished) {
        resolve_destroy(r);
    }
}

static void *resolve_thread(void *arg) {
    Resolve *r = (Resolve *) arg;
    struct addrinfo hints;
    struct addrinfo *res = NULL;
    unsigned char addr[4];
    int ok = 0;
    int abandoned;

    memset(&hints, 0, sizeof(hints));
    hints.ai_family   = AF_INET;      /* MIDP's address buffer is four bytes */
    hints.ai_socktype = SOCK_STREAM;

    /* r->host is not touched by the VM thread once the thread starts, so no lock here. */
    if (getaddrinfo(r->host, NULL, &hints, &res) == 0 && res != NULL) {
        struct sockaddr_in *in = (struct sockaddr_in *) res->ai_addr;

        memcpy(addr, &in->sin_addr.s_addr, 4);
        ok = 1;
    }
    if (res != NULL) {
        freeaddrinfo(res);
    }

    pthread_mutex_lock(&r->lock);
    if (ok) {
        memcpy(r->addr, addr, 4);
    }
    r->ok = ok;
    r->done = 1;
    abandoned = r->abandoned;
    pthread_mutex_unlock(&r->lock);

    /*
     * The VM thread gave up while this was running, so nobody will read the answer and
     * nobody else will free it. Last one out.
     */
    if (abandoned) {
        resolve_destroy(r);
    }
    return NULL;
}

/* ------------------------------------------------------------------- helpers */

int vkvm_set_nonblocking(int fd) {
    return vkvm_sock_set_nonblocking(fd);
}

int vkvm_socket_pending_error(int fd) {
    int err = 0;
    vkvm_socklen_t len = sizeof(err);

    if (getsockopt(fd, SOL_SOCKET, SO_ERROR, VKVM_SOCKOPT_CAST &err, &len) != 0) {
        return vkvm_sock_errno();
    }
    return err;
}

int vkvm_socket_available(int fd) {
    int n = 0;

    if (vkvm_sock_available(fd, &n) != 0) {
        return 0;
    }
    return n;
}

/* ---------------------------------------------------------------- the pump */

/* Any operation waiting for readiness or a name lookup: the pump must keep running. */
static int vkvm_net_any_pending(void) {
    Socket *s;

    for (s = sockets; s != NULL; s = s->next) {
        if (s->pending != VKVM_OP_NONE) {
            return 1;
        }
    }
    return 0;
}

void vkvm_net_pump(void) {
    vkvm_pollfd fds[16];
    Socket *watched[16];
    int n = 0;
    Socket *s;
    int i;

    /*
     * Zero timeout. This runs inside the slice loop, so it must return at once -- a
     * timeout here would be a sleep taken out of the MIDlet's frame budget, and on a
     * frame-driven frontend that is a dropped frame per slice.
     */
    /*
     * Name lookups first, and separately: they have no descriptor to poll. The answer
     * arrives in a result slot the resolver thread fills, and this is the VM thread, so
     * this is the only place allowed to turn it into an event.
     */
    for (s = sockets; s != NULL; s = s->next) {
        Resolve *r;
        int ready;
        int ok = 0;

        if (s->pending != VKVM_OP_RESOLVE || s->resolve == NULL) {
            continue;
        }
        r = s->resolve;
        pthread_mutex_lock(&r->lock);
        ready = r->done;
        if (ready) {
            ok = r->ok;
        }
        pthread_mutex_unlock(&r->lock);

        if (ready) {
            /* Cleared before notifying, for the reason given below the poll. */
            s->pending = VKVM_OP_NONE;
            javanotify_socket_event(JAVACALL_EVENT_NETWORK_GETHOSTBYNAME_COMPLETED,
                                    (javacall_handle) s,
                                    ok ? JAVACALL_OK : JAVACALL_FAIL);
        }
    }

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

    if (n > 0) {
        int rc = vkvm_sock_poll(fds, n, 0);

        vkvm_net_trace("pump watching %d fd=%d events=0x%x -> poll %d revents=0x%x",
                       n, fds[0].fd, (unsigned) fds[0].events, rc,
                       (unsigned) fds[0].revents);
        if (rc <= 0) {
            return;
        }
    } else {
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
        vkvm_net_trace("pump fd=%d revents=0x%x -> event %d", s->fd,
                       (unsigned) fds[i].revents, (int) type);
        s->pending = VKVM_OP_NONE;
        javanotify_socket_event(type, (javacall_handle) s, result);
    }
}

/* -------------------------------------------------------- init and shutdown */

javacall_result javacall_network_init_start(void) {
    /*
     * Winsock does nothing until WSAStartup has run, and fails every call with
     * WSANOTINITIALISED rather than anything that names the cause. A no-op on POSIX, so
     * the call sits here unconditionally rather than behind an #ifdef at the one place
     * the VM is guaranteed to reach before it opens a socket.
     */
    if (vkvm_sock_startup() != 0) {
        return JAVACALL_FAIL;
    }
    vkvm_net_set_pump(vkvm_net_pump);
    vkvm_net_set_busy(vkvm_net_any_pending);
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
        Socket *s = sockets;

        vkvm_socket_destroy(s);      /* closes the descriptor if it is still open */
        vkvm_socket_free(s);         /* and only here does the struct go */
    }
    vkvm_net_set_pump(NULL);
    vkvm_net_set_busy(NULL);
    return JAVACALL_OK;
}

javacall_result javacall_network_finalize_finish(void) {
    return JAVACALL_OK;
}

/* ------------------------------------------------------------- name lookup */

/*
 * Returns at once for a literal address, and otherwise hands the name to a thread and
 * answers JAVACALL_WOULD_BLOCK. See the resolver above for why the thread cannot post the
 * completion itself.
 */
javacall_result javacall_network_gethostbyname_start(char *hostname,
                                                     unsigned char *pAddress, int maxLen,
                                                     int *pLen, javacall_handle *pHandle,
                                                     void **pContext) {
    struct in_addr literal;
    Socket *token;
    Resolve *r;
    pthread_t tid;

    if (pHandle != NULL) {
        *pHandle = NULL;
    }
    if (pContext != NULL) {
        *pContext = NULL;
    }
    if (hostname == NULL || pAddress == NULL || pLen == NULL || maxLen < 4) {
        return JAVACALL_FAIL;
    }

    /*
     * A literal address is not a lookup. Starting a thread to parse "127.0.0.1" would
     * cost a thread and a slice of latency to answer a question inet_pton answers here,
     * and it is the common case on a device with no DNS configured at all.
     */
    if (inet_pton(AF_INET, hostname, &literal) == 1) {
        memcpy(pAddress, &literal.s_addr, 4);
        *pLen = 4;
        return JAVACALL_OK;
    }

    if (strlen(hostname) >= VKVM_MAX_HOST_LENGTH) {
        return JAVACALL_FAIL;
    }

    /*
     * The handle is a Socket with no descriptor.
     *
     * MIDP passes this handle back to javacall_network_error() and to _finish, and those
     * take a javacall_handle that every other entry point here treats as a Socket*. A
     * second kind of handle would make each of them guess which it had been given.
     */
    token = vkvm_socket_alloc();
    if (token == NULL) {
        return JAVACALL_FAIL;
    }

    r = (Resolve *) calloc(1, sizeof(Resolve));
    if (r == NULL) {
        vkvm_socket_free(token);
        return JAVACALL_FAIL;
    }
    if (pthread_mutex_init(&r->lock, NULL) != 0) {
        free(r);
        vkvm_socket_free(token);
        return JAVACALL_FAIL;
    }
    strcpy(r->host, hostname);

    token->resolve = r;
    token->pending = VKVM_OP_RESOLVE;

    /*
     * Detached: nothing joins it. The handover in vkvm_resolve_release is what makes that
     * safe -- whoever finishes last frees the Resolve, so there is no moment where this
     * side has to wait for the thread in order to reclaim memory.
     */
    if (pthread_create(&tid, NULL, resolve_thread, r) != 0) {
        token->resolve = NULL;
        resolve_destroy(r);
        vkvm_socket_free(token);
        return JAVACALL_FAIL;
    }
    pthread_detach(tid);

    if (pHandle != NULL) {
        *pHandle = (javacall_handle) token;
    }
    return JAVACALL_WOULD_BLOCK;
}

javacall_result javacall_network_gethostbyname_finish(unsigned char *pAddress, int maxLen,
                                                      int *pLen, javacall_handle handle,
                                                      void *context) {
    Socket *token = (Socket *) handle;
    Resolve *r;
    int done;
    int ok = 0;

    (void) context;
    if (token == NULL || token->resolve == NULL ||
        pAddress == NULL || pLen == NULL || maxLen < 4) {
        return JAVACALL_FAIL;
    }
    r = token->resolve;

    pthread_mutex_lock(&r->lock);
    done = r->done;
    if (done) {
        ok = r->ok;
        if (ok) {
            memcpy(pAddress, r->addr, 4);
        }
    }
    pthread_mutex_unlock(&r->lock);

    if (!done) {
        /*
         * MIDP asked before the pump said so. Legal, and the answer is to keep waiting --
         * the token is still on the live list with VKVM_OP_RESOLVE, unless the pump has
         * already cleared it, in which case the next slice would never look again.
         */
        token->pending = VKVM_OP_RESOLVE;
        return JAVACALL_WOULD_BLOCK;
    }

    *pLen = 4;
    /*
     * The token dies with the lookup. It holds no descriptor and MIDP has no other use
     * for it; keeping it would leak one Socket per name resolved.
     */
    vkvm_socket_destroy(token);
    return ok ? JAVACALL_OK : JAVACALL_FAIL;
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
    vkvm_socklen_t len = sizeof(addr);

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
    vkvm_socklen_t len = sizeof(addr);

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
    vkvm_socklen_t len = sizeof(addr);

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
    vkvm_socklen_t len = sizeof(addr);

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
    vkvm_socklen_t len = sizeof(local);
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
    vkvm_sock_close(fd);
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
    vkvm_socklen_t len = sizeof(int);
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
        if (getsockopt(s->fd, level, name, VKVM_SOCKOPT_CAST pOptval, &len) != 0) {
            return JAVACALL_FAIL;
        }
        *pOptval = !*pOptval;
        return JAVACALL_OK;
    case JAVACALL_SOCK_LINGER:
        len = sizeof(lin);
        if (getsockopt(s->fd, SOL_SOCKET, SO_LINGER, VKVM_SOCKOPT_CAST &lin, &len) != 0) {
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
    return (getsockopt(s->fd, level, name, VKVM_SOCKOPT_CAST pOptval, &len) == 0)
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
        return (setsockopt(s->fd, SOL_SOCKET, SO_LINGER, VKVM_SOCKOPT_CAST &lin, sizeof(lin)) == 0)
            ? JAVACALL_OK : JAVACALL_FAIL;
    case JAVACALL_SOCK_KEEPALIVE: name = SO_KEEPALIVE; break;
    case JAVACALL_SOCK_RCVBUF:    name = SO_RCVBUF;    break;
    case JAVACALL_SOCK_SNDBUF:    name = SO_SNDBUF;    break;
    default:
        return JAVACALL_FAIL;
    }
    return (setsockopt(s->fd, level, name, VKVM_SOCKOPT_CAST &value, sizeof(value)) == 0)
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
