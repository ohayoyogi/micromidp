/*
 * What socket.c and network.c share: the handle, and the poll that drives them.
 *
 * Everything here is private to this directory. It is not a porting interface -- a target
 * that wants sockets provides its own socket.c and network.c, the way this one does, and
 * owes nothing to this header.
 */

#ifndef VKVM_NET_POSIX_H
#define VKVM_NET_POSIX_H

#include <javacall_network.h>
#include <javacall_socket.h>

/* Brings the socket API in, spelled the same on both platforms. See the header. */
#include "vkvm_net_compat.h"

#include <pthread.h>

/* Which operation a socket is waiting on, so the poll knows which way to watch it. */
typedef enum {
    VKVM_OP_NONE = 0,
    VKVM_OP_CONNECT,
    VKVM_OP_READ,
    VKVM_OP_WRITE,
    VKVM_OP_ACCEPT,
    VKVM_OP_RESOLVE       /* no descriptor: a name lookup running on its own thread */
} javacall_op;

/*
 * A name lookup in flight.
 *
 * Its lifetime is NOT the Socket's. MIDP may abandon a lookup -- close the connection
 * while the resolver is still in getaddrinfo() -- and the thread would then write into
 * freed memory. So whoever is last frees it: the VM thread sets `abandoned` and walks
 * away, the thread sees it on waking and frees; if the thread finished first, the VM
 * thread frees. `lock` guards every field below it.
 */
typedef struct Resolve {
    pthread_mutex_t lock;
    char            host[256];      /* MAX_HOST_LENGTH; see network.c */
    unsigned char   addr[4];
    int             done;           /* the thread has finished */
    int             ok;
    int             abandoned;      /* the VM thread gave up first */
} Resolve;

/*
 * A socket.
 *
 * MIDP's javacall_handle is a void* it never looks inside, so this could have been an fd
 * cast to a pointer -- and could not have carried `pending`, which the poll needs, nor
 * told fd 0 apart from "no handle".
 */
typedef struct Socket {
    int             fd;
    javacall_op     pending;      /* what the poll should watch for, if anything */
    int             connected;    /* a non-blocking connect has completed */
    int             listening;
    int             eof;          /* the peer shut down; recv returned 0 */
    int             closed;       /* close_start ran; the struct outlives it, see .c */
    int             last_errno;   /* for javacall_network_error */
    Resolve        *resolve;      /* set only while pending == VKVM_OP_RESOLVE */
    struct Socket  *next;         /* the live list, walked by the poll */
} Socket;

/*
 * Tracing, because this layer's failures are silent by construction.
 *
 * A missed notification looks like a MIDlet that stopped, with data sitting unread in the
 * socket and no error anywhere. Nothing in the log says which call was last, and the
 * answer is never the same twice. Enable with VKVM_NET_TRACE=1.
 */
void vkvm_net_trace(const char *fmt, ...);

/* ------------------------------------------------------------- the live list */

Socket *vkvm_socket_alloc(void);
void    vkvm_socket_free(Socket *s);      /* never opened, or fd already closed */
void    vkvm_socket_destroy(Socket *s);   /* close the fd; the struct stays, see .c */

/* ------------------------------------------------------------------- helpers */

/*
 * Give up on a lookup. Frees the Resolve if its thread has finished, and otherwise marks
 * it so the thread frees it instead. Call from the VM thread only.
 */
void vkvm_resolve_release(Resolve *r);

int vkvm_set_nonblocking(int fd);
int vkvm_socket_pending_error(int fd);    /* SO_ERROR, or 0 */
int vkvm_socket_available(int fd);

/*
 * One pass over every socket with an operation outstanding, posting
 * javanotify_socket_event() for each that can now proceed.
 *
 * Registered with vkvm_net_set_pump() so the slice loop calls it. MUST run on the VM
 * thread: see javacall/implementation/common/vkvm_net.h for why a thread of its own
 * would corrupt the event queue.
 */
void vkvm_net_pump(void);

#endif /* VKVM_NET_POSIX_H */
