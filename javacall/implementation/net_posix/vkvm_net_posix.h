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

/* Which operation a socket is waiting on, so the poll knows which way to watch it. */
typedef enum {
    VKVM_OP_NONE = 0,
    VKVM_OP_CONNECT,
    VKVM_OP_READ,
    VKVM_OP_WRITE,
    VKVM_OP_ACCEPT
} javacall_op;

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
    int             last_errno;   /* for javacall_network_error */
    struct Socket  *next;         /* the live list, walked by the poll */
} Socket;

/* ------------------------------------------------------------- the live list */

Socket *vkvm_socket_alloc(void);
void    vkvm_socket_free(Socket *s);      /* never opened, or fd already closed */
void    vkvm_socket_destroy(Socket *s);   /* close the fd and free */

/* ------------------------------------------------------------------- helpers */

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
