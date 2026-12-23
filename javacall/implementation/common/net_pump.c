/*
 * The slice-loop hook for a network implementation. See vkvm_net.h for why it is a
 * pointer and why the work must not be done on a thread of its own.
 */

#include "vkvm_net.h"

#include <stddef.h>   /* NULL: this file needs nothing else */

/*
 * Not volatile and not atomic, deliberately.
 *
 * Both the setter and the reader run on the VM thread: javacall_network_init_start() is
 * called by MIDP, and vkvm_net_poll() by the slice driver. If that ever stops being true
 * the fix is not to decorate this variable -- it is that the event queue underneath has
 * no locking either, so a second thread was already unsafe.
 */
static void (*net_pump)(void);

static int (*net_busy)(void);

void vkvm_net_set_pump(void (*pump)(void)) {
    net_pump = pump;
}

void vkvm_net_set_busy(int (*busy)(void)) {
    net_busy = busy;
}

int vkvm_net_busy(void) {
    return net_busy != NULL && net_busy();
}

void vkvm_net_poll(void) {
    if (net_pump != NULL) {
        net_pump();
    }
}
