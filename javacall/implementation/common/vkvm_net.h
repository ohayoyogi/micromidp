/*
 * The one hook a network implementation needs from the rest of the port.
 *
 * WHY THIS EXISTS AT ALL, AND WHY IT IS NOT A THREAD
 *
 * javacall's socket API is asynchronous: an operation's _start may answer
 * JAVACALL_WOULD_BLOCK, and the platform is then required to call
 * javanotify_socket_event() once the operation can proceed, after which MIDP calls
 * _finish. Something therefore has to notice readiness and post that event.
 *
 * The obvious way to do that is a thread that sits in poll(). IT IS NOT SAFE HERE.
 * javanotify_socket_event() reaches javacall_event_send(), and the slave-mode queue in
 * javacall/implementation/share/events/events_slave_mode.c has NO LOCKING WHATSOEVER --
 * it writes eventsArray[event_index], advances the index and increments size with no
 * mutex, no atomic and no memory barrier. Posting from a second thread races the VM
 * thread draining it, and the failure would be a lost or duplicated event rather than a
 * crash: the kind that shows up as a MIDlet that hangs once a day.
 *
 * So the poll runs ON THE VM THREAD, once per time slice, which is what this hook is.
 * The slice loop already exists on every target; each driver calls vkvm_net_poll() next
 * to its javanotify_vm_timeslice(), and the network implementation registers what to do.
 *
 * WHY A FUNCTION POINTER RATHER THAN A DIRECT CALL. Most targets have no network
 * implementation compiled in at all -- the MCUs have no sockets, and the Vita's are not
 * written yet -- so a direct call would not link. With a pointer, vkvm_net_poll() is a
 * null check that every target can afford, and the implementation opts in from
 * javacall_network_init_start(). This file therefore has no network dependency of its
 * own and belongs in common/, where it is compiled everywhere.
 */

#ifndef VKVM_NET_H
#define VKVM_NET_H

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Run the network implementation's pending work, if there is one. Cheap and safe to call
 * when there is not: it is a null check.
 *
 * MUST be called on the thread that calls javanotify_vm_timeslice(), and only there. See
 * the note above about the event queue.
 */
void vkvm_net_poll(void);

/*
 * Register the pump. Called by the network implementation when it initialises; pass NULL
 * to unregister on shutdown.
 */
void vkvm_net_set_pump(void (*pump)(void));

/**
 * The implementation says whether an operation is waiting (readiness or a name lookup). A
 * frontend that sleeps between slices keeps calling vkvm_net_poll() often while it is.
 */
void vkvm_net_set_busy(int (*busy)(void));
int vkvm_net_busy(void);

#ifdef __cplusplus
}
#endif

#endif /* VKVM_NET_H */
