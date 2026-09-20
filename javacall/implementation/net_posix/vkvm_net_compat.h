/*
 * The handful of places where Winsock and BSD sockets disagree.
 *
 * WHY A SHIM AND NOT A SECOND DIRECTORY
 *
 * VKVM_NET_JC_DIR exists so a target can bring its own sockets, and Windows looked like
 * the case it was built for. It is not. Winsock answers to the same names for socket,
 * connect, bind, listen, accept, send, recv, shutdown, getsockopt, setsockopt,
 * getsockname, getpeername, getaddrinfo, inet_pton and inet_ntop -- the whole surface
 * network.c and socket.c use, minus the nine things below. A net_winsock/ would have been
 * 1,300 lines of which about 25 differed, and every later fix to the poll or to the
 * resolver's lifetime would have had to land twice and stay landed.
 *
 * So the sources stay single, and the differences live here where they can be counted.
 * The directory keeps its name: the code in it is still written against POSIX sockets,
 * and this header is what makes Windows answer to that.
 *
 * WHAT ACTUALLY DIFFERS
 *
 *   close            closesocket. A Winsock SOCKET is not a file descriptor.
 *   errno            WSAGetLastError. Winsock never touches errno.
 *   E* constants     WSAE*. Same meanings, different numbers.
 *   O_NONBLOCK       ioctlsocket(FIONBIO). No fcntl at all.
 *   ioctl(FIONREAD)  ioctlsocket(FIONREAD).
 *   poll             WSAPoll, which takes the same struct under another name.
 *   MSG_NOSIGNAL     There is no SIGPIPE to suppress, so it is zero.
 *   SHUT_WR          SD_SEND.
 *   getsockopt       Takes char* where POSIX takes void*.
 *   (and)            Winsock needs WSAStartup before any of it works.
 */

#ifndef VKVM_NET_COMPAT_H
#define VKVM_NET_COMPAT_H

#if defined(_WIN32)

/* winsock2.h must precede windows.h, which ws2tcpip.h pulls in. */
#include <winsock2.h>
#include <ws2tcpip.h>

typedef int vkvm_socklen_t;

/*
 * POSIX names the type behind in_addr.s_addr; Winsock leaves it as the ULONG the struct
 * declares and never names it. network.c wants the name for a literal address it builds
 * by hand, so supply it rather than spell the type differently on each platform.
 */
typedef u_long in_addr_t;

#define VKVM_EWOULDBLOCK   WSAEWOULDBLOCK
#define VKVM_EAGAIN        WSAEWOULDBLOCK   /* one value on Winsock, two on POSIX */
#define VKVM_EINPROGRESS   WSAEWOULDBLOCK   /* a non-blocking connect reports this */
#define VKVM_EALREADY      WSAEALREADY
#define VKVM_EINTR         WSAEINTR

#define VKVM_MSG_NOSIGNAL  0
#define VKVM_SHUT_WR       SD_SEND

#define VKVM_SOCKOPT_CAST  (char *)

static int vkvm_sock_errno(void) {
    return WSAGetLastError();
}

static int vkvm_sock_close(int fd) {
    return closesocket((SOCKET) fd);
}

static int vkvm_sock_set_nonblocking(int fd) {
    u_long on = 1;
    return (ioctlsocket((SOCKET) fd, FIONBIO, &on) == 0) ? 0 : -1;
}

static int vkvm_sock_available(int fd, int *pCount) {
    u_long n = 0;
    if (ioctlsocket((SOCKET) fd, FIONREAD, &n) != 0) {
        return -1;
    }
    *pCount = (int) n;
    return 0;
}

/*
 * WSAPoll is WSAPOLLFD and the same POLLIN/POLLOUT bits, so the caller's array needs no
 * translation -- only the name does.
 */
#define vkvm_pollfd   WSAPOLLFD
#define vkvm_sock_poll(fds, n, timeout) WSAPoll((fds), (ULONG) (n), (INT) (timeout))

/*
 * Winsock is refcounted per process and does nothing until started. Called from the
 * first entry point that needs a socket; a second call is cheap and is why this is not
 * guarded by a flag the caller has to own.
 */
static int vkvm_sock_startup(void) {
    WSADATA wsa;
    return (WSAStartup(MAKEWORD(2, 2), &wsa) == 0) ? 0 : -1;
}

#else /* POSIX */

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>   /* TCP_NODELAY; winsock2.h declares it itself */
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <unistd.h>

typedef socklen_t vkvm_socklen_t;

#define VKVM_EWOULDBLOCK   EWOULDBLOCK
#define VKVM_EAGAIN        EAGAIN
#define VKVM_EINPROGRESS   EINPROGRESS
#define VKVM_EALREADY      EALREADY
#define VKVM_EINTR         EINTR

#define VKVM_MSG_NOSIGNAL  MSG_NOSIGNAL
#define VKVM_SHUT_WR       SHUT_WR

#define VKVM_SOCKOPT_CAST  /* nothing: POSIX takes void* */

static int vkvm_sock_errno(void) {
    return errno;
}

static int vkvm_sock_close(int fd) {
    return close(fd);
}

static int vkvm_sock_set_nonblocking(int fd) {
    int flags = fcntl(fd, F_GETFL, 0);
    if (flags < 0) {
        return -1;
    }
    return fcntl(fd, F_SETFL, flags | O_NONBLOCK);
}

static int vkvm_sock_available(int fd, int *pCount) {
    int n = 0;
    if (ioctl(fd, FIONREAD, &n) != 0) {
        return -1;
    }
    *pCount = n;
    return 0;
}

#define vkvm_pollfd   struct pollfd
#define vkvm_sock_poll(fds, n, timeout) poll((fds), (nfds_t) (n), (timeout))

/* Nothing to start: POSIX sockets work as soon as the process does. */
static int vkvm_sock_startup(void) {
    return 0;
}

#endif /* _WIN32 */

#endif /* VKVM_NET_COMPAT_H */
