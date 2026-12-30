/*
 * Client and server sockets on a POSIX host.
 *
 * WHAT SHADOWS WHAT
 *
 * This file replaces javacall/implementation/stubs/midp/socket.c for whichever
 * configuration lists the VKVM_NET component before MIDP -- today only
 * configuration/linux. The build collects source BASENAMES and resolves them through a
 * VPATH built in JSR_LIST order, so `socket.c` here wins and the stub is never compiled.
 *
 * That is per FILE, not per function: every symbol the stub defined has to be defined
 * here or the link fails. That is why the optional entry points are present below even
 * where they do nothing useful.
 *
 * THE ASYNCHRONOUS CONTRACT, AND HOW IT IS MET
 *
 * Each operation is a _start and a _finish. _start may answer JAVACALL_WOULD_BLOCK, and
 * the platform then owes MIDP one javanotify_socket_event() when the operation can make
 * progress; MIDP calls _finish after that. An implementation that blocks inside _start
 * instead would be simpler and wrong: CLDC HI schedules Java threads inside one OS
 * thread, so a blocked native call stops every Java thread, the MIDlet's screen included.
 *
 * So the sockets are non-blocking, and readiness is noticed by a poll() driven from the
 * slice loop (vkvm_net.h). Nothing here runs on a thread of its own -- the event queue
 * underneath has no locking.
 *
 * WHAT A HANDLE IS
 *
 * javacall_handle is a void*, and MIDP treats it as opaque. It is a Socket* here rather
 * than a file descriptor cast to a pointer, because an fd alone cannot carry what the
 * poll needs: which operation is outstanding, and whether the connect has completed.
 * Casting an int to a pointer would also make fd 0 indistinguishable from "no handle".
 */

#include "vkvm_net_posix.h"

/* Safe on a null handle, which is what a failed open hands back. */
#define SOCK_FD(h) (((h) == NULL) ? -1 : ((Socket *) (h))->fd)

#include <string.h>

/* ------------------------------------------------------------------ opening */

javacall_result javacall_socket_open_start(unsigned char *ipBytes, int port,
                                           javacall_handle *pHandle,
                                           void **pContext) {
    Socket *s;
    struct sockaddr_in addr;
    int rc;
    int err;

    if (pHandle == NULL || ipBytes == NULL) {
        return JAVACALL_FAIL;
    }
    *pHandle = NULL;
    if (pContext != NULL) {
        *pContext = NULL;
    }

    s = vkvm_socket_alloc();
    if (s == NULL) {
        return JAVACALL_FAIL;
    }

    s->fd = socket(AF_INET, SOCK_STREAM, 0);
    if (s->fd < 0) {
        vkvm_socket_free(s);
        return JAVACALL_FAIL;
    }
    if (vkvm_set_nonblocking(s->fd) != 0) {
        vkvm_socket_destroy(s);
        return JAVACALL_FAIL;
    }

    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port   = htons((unsigned short) port);
    /* ipBytes is four bytes in network order -- MIDP has already resolved the name. */
    memcpy(&addr.sin_addr.s_addr, ipBytes, 4);

    rc = connect(s->fd, (struct sockaddr *) &addr, sizeof(addr));
    if (rc == 0) {
        /*
         * Connected within the call. Loopback does this, which is exactly the case the
         * test suite uses, so this path is the common one here and the rare one in the
         * field. Report success rather than inventing a notification MIDP is not waiting
         * for yet.
         */
        s->connected = 1;
        *pHandle = (javacall_handle) s;
        return JAVACALL_OK;
    }
    err = vkvm_sock_errno();
    if (err == VKVM_EINPROGRESS || err == VKVM_EALREADY || err == VKVM_EWOULDBLOCK) {
        s->pending = VKVM_OP_CONNECT;
        *pHandle = (javacall_handle) s;
        return JAVACALL_WOULD_BLOCK;
    }

    s->last_errno = err;
    vkvm_socket_destroy(s);
    return JAVACALL_FAIL;
}

javacall_result javacall_socket_open_finish(javacall_handle handle, void *context) {
    Socket *s = (Socket *) handle;
    int err;

    (void) context;
    if (s == NULL) {
        return JAVACALL_FAIL;
    }
    if (s->connected) {
        return JAVACALL_OK;
    }

    /*
     * SO_ERROR is the only way to learn whether a non-blocking connect succeeded. A
     * failed one makes the socket writable exactly like a successful one does, so the
     * poll cannot tell them apart and this is where the answer comes from.
     */
    err = vkvm_socket_pending_error(s->fd);
    if (err == 0) {
        s->connected = 1;
        s->pending = VKVM_OP_NONE;
        return JAVACALL_OK;
    }
    if (err == VKVM_EINPROGRESS || err == VKVM_EALREADY) {
        return JAVACALL_WOULD_BLOCK;
    }
    s->last_errno = err;
    return JAVACALL_FAIL;
}

/* ------------------------------------------------------------------ reading */

static javacall_result read_once(Socket *s, unsigned char *pData, int len,
                                 int *pBytesRead, javacall_op op) {
    ssize_t n;
    int err;


    if (s == NULL || s->closed || pData == NULL || pBytesRead == NULL) {
        return JAVACALL_FAIL;
    }
    *pBytesRead = 0;

    n = recv(s->fd, (char *) pData, (int) len, 0);
    err = vkvm_sock_errno();
    if (n > 0) {
        *pBytesRead = (int) n;
        s->pending = VKVM_OP_NONE;
        return JAVACALL_OK;
    }
    if (n == 0) {
        /*
         * Orderly shutdown by the peer. MIDP reads end-of-stream from a zero-length
         * successful read, NOT from an error -- returning JAVACALL_FAIL here turns the
         * normal end of an HTTP response into an IOException.
         */
        s->eof = 1;
        s->pending = VKVM_OP_NONE;
        return JAVACALL_OK;
    }
    if (err == VKVM_EWOULDBLOCK || err == VKVM_EAGAIN || err == VKVM_EINTR) {
        s->pending = op;
        return JAVACALL_WOULD_BLOCK;
    }
    s->last_errno = err;
    return JAVACALL_FAIL;
}

javacall_result javacall_socket_read_start(javacall_handle handle, unsigned char *pData,
                                           int len, int *pBytesRead, void **pContext) {
    javacall_result r;

    if (pContext != NULL) {
        *pContext = NULL;
    }
    r = read_once((Socket *) handle, pData, len, pBytesRead, VKVM_OP_READ);
    vkvm_net_trace("read_start  fd=%d -> %d n=%d", SOCK_FD(handle), (int) r,
                   (pBytesRead == NULL) ? -1 : *pBytesRead);
    return r;
}

javacall_result javacall_socket_read_finish(javacall_handle handle, unsigned char *pData,
                                            int len, int *pBytesRead, void *context) {
    javacall_result r;

    (void) context;
    r = read_once((Socket *) handle, pData, len, pBytesRead, VKVM_OP_READ);
    vkvm_net_trace("read_finish fd=%d -> %d n=%d", SOCK_FD(handle), (int) r,
                   (pBytesRead == NULL) ? -1 : *pBytesRead);
    return r;
}

/* ------------------------------------------------------------------ writing */

static javacall_result write_once(Socket *s, char *pData, int len, int *pBytesWritten,
                                  javacall_op op) {
    ssize_t n;
    int err;


    if (s == NULL || s->closed || pData == NULL || pBytesWritten == NULL) {
        return JAVACALL_FAIL;
    }
    *pBytesWritten = 0;

    /*
     * MSG_NOSIGNAL: without it a write to a socket the peer has closed raises SIGPIPE,
     * whose default action kills the process. A MIDlet writing to a connection that went
     * away has to see an IOException, not take the VM down with it.
     */
    n = send(s->fd, (const char *) pData, (int) len, VKVM_MSG_NOSIGNAL);
    err = vkvm_sock_errno();
    if (n >= 0) {
        *pBytesWritten = (int) n;
        s->pending = VKVM_OP_NONE;
        return JAVACALL_OK;
    }
    if (err == VKVM_EWOULDBLOCK || err == VKVM_EAGAIN || err == VKVM_EINTR) {
        s->pending = op;
        return JAVACALL_WOULD_BLOCK;
    }
    s->last_errno = err;
    return JAVACALL_FAIL;
}

javacall_result javacall_socket_write_start(javacall_handle handle, char *pData, int len,
                                            int *pBytesWritten, void **pContext) {
    if (pContext != NULL) {
        *pContext = NULL;
    }
    {
        javacall_result r = write_once((Socket *) handle, pData, len, pBytesWritten,
                                       VKVM_OP_WRITE);
        vkvm_net_trace("write_start fd=%d -> %d", SOCK_FD(handle), (int) r);
        return r;
    }
}

javacall_result javacall_socket_write_finish(javacall_handle handle, char *pData, int len,
                                             int *pBytesWritten, void *context) {
    (void) context;
    return write_once((Socket *) handle, pData, len, pBytesWritten, VKVM_OP_WRITE);
}

/* ------------------------------------------------------------------ closing */

javacall_result javacall_socket_close_start(javacall_handle handle, void **pContext) {
    Socket *s = (Socket *) handle;

    if (pContext != NULL) {
        *pContext = NULL;
    }
    vkvm_net_trace("close fd=%d", (s == NULL) ? -1 : s->fd);
    if (s == NULL) {
        return JAVACALL_FAIL;
    }
    /*
     * Closing completes immediately. close() on a non-blocking socket does not wait for
     * the remaining output to drain, and MIDP does not ask it to: a connection whose
     * output matters has already been flushed by the stream above.
     */
    vkvm_socket_destroy(s);
    return JAVACALL_OK;
}

javacall_result javacall_socket_close_finish(javacall_handle handle, void *context) {
    (void) handle;
    (void) context;
    /* Never reached: close_start does not return WOULD_BLOCK. */
    return JAVACALL_OK;
}

/* ------------------------------------------------------------------ enquiry */

javacall_result javacall_socket_available(javacall_handle handle, int *pBytesAvailable) {
    Socket *s = (Socket *) handle;

    if (s == NULL || pBytesAvailable == NULL) {
        return JAVACALL_FAIL;
    }
    *pBytesAvailable = vkvm_socket_available(s->fd);
    return JAVACALL_OK;
}

javacall_result javacall_socket_shutdown_output(javacall_handle handle) {
    Socket *s = (Socket *) handle;

    if (s == NULL) {
        return JAVACALL_FAIL;
    }
    return (shutdown(s->fd, VKVM_SHUT_WR) == 0) ? JAVACALL_OK : JAVACALL_FAIL;
}

/* ------------------------------------------------------------ server sockets */

/*
 * Server sockets are implemented because the file has to define these symbols anyway and
 * the work is small. MIDP reaches them through the serversocket:// protocol, which is not
 * what this file was written for; they are untested beyond compiling.
 */

javacall_result javacall_server_socket_open_start(int port, void **pHandle,
                                                  void **pContext) {
    Socket *s;
    struct sockaddr_in addr;
    int on = 1;
    int err;

    if (pHandle == NULL) {
        return JAVACALL_FAIL;
    }
    *pHandle = NULL;
    if (pContext != NULL) {
        *pContext = NULL;
    }

    s = vkvm_socket_alloc();
    if (s == NULL) {
        return JAVACALL_FAIL;
    }
    s->fd = socket(AF_INET, SOCK_STREAM, 0);
    if (s->fd < 0) {
        vkvm_socket_free(s);
        return JAVACALL_FAIL;
    }
    (void) setsockopt(s->fd, SOL_SOCKET, SO_REUSEADDR, VKVM_SOCKOPT_CAST &on, sizeof(on));
    if (vkvm_set_nonblocking(s->fd) != 0) {
        vkvm_socket_destroy(s);
        return JAVACALL_FAIL;
    }

    memset(&addr, 0, sizeof(addr));
    addr.sin_family      = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port        = htons((unsigned short) port);

    if (bind(s->fd, (struct sockaddr *) &addr, sizeof(addr)) != 0 ||
        listen(s->fd, 5) != 0) {
        err = vkvm_sock_errno();
        s->last_errno = err;
        vkvm_socket_destroy(s);
        return JAVACALL_FAIL;
    }

    s->listening = 1;
    *pHandle = (void *) s;
    return JAVACALL_OK;
}

javacall_result javacall_server_socket_open_finish(void *handle, void *context) {
    (void) handle;
    (void) context;
    return JAVACALL_OK;
}

static javacall_result accept_once(Socket *s, javacall_handle *newhandle) {
    Socket *client;
    int fd;
    int err;

    if (s == NULL || newhandle == NULL) {
        return JAVACALL_FAIL;
    }
    *newhandle = NULL;

    fd = accept(s->fd, NULL, NULL);
    err = vkvm_sock_errno();
    if (fd < 0) {
        if (err == VKVM_EWOULDBLOCK || err == VKVM_EAGAIN || err == VKVM_EINTR) {
            s->pending = VKVM_OP_ACCEPT;
            return JAVACALL_WOULD_BLOCK;
        }
        s->last_errno = err;
        return JAVACALL_FAIL;
    }

    client = vkvm_socket_alloc();
    if (client == NULL) {
        vkvm_sock_close(fd);
        return JAVACALL_FAIL;
    }
    client->fd = fd;
    client->connected = 1;
    if (vkvm_set_nonblocking(fd) != 0) {
        vkvm_socket_destroy(client);
        return JAVACALL_FAIL;
    }

    s->pending = VKVM_OP_NONE;
    *newhandle = (javacall_handle) client;
    return JAVACALL_OK;
}

javacall_result javacall_server_socket_accept_start(javacall_handle handle,
                                                    javacall_handle *newhandle) {
    return accept_once((Socket *) handle, newhandle);
}

javacall_result javacall_server_socket_accept_finish(javacall_handle handle,
                                                     javacall_handle *newhandle) {
    return accept_once((Socket *) handle, newhandle);
}
