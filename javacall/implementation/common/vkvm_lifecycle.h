/*
 * The slave-mode driving loop, as seen from outside.
 *
 * MIDP in the javacall configuration does not own the main loop: it runs one time slice
 * per call and returns. Someone has to call it. Which "someone" that is differs per
 * target -- a bare main() here, retro_run in the libretro core -- so the two pieces are
 * split: lifecycle.c owns the flag MIDP sets, and the driver owns the loop.
 *
 * The protocol, in full:
 *
 *   javanotify_vm_timeslice()   runs one slice. Returns milliseconds until the next one
 *                               is needed; -1 = nothing pending, wake on an event;
 *                               -2 = the VM has finished and must not be called again.
 *
 *   javacall_schedule_vm_timeslice()   called BY MIDP, from any thread, to say that Java
 *                               threads became runnable and the -1 should be cut short.
 *
 * Calling javanotify_vm_timeslice again after it has returned -2 runs the VM after it has
 * torn itself down. vkvm_run_vm_loop() is the one place that has to get that right.
 */

#ifndef VKVM_LIFECYCLE_H
#define VKVM_LIFECYCLE_H

/** Non-zero if MIDP has asked for a slice since the flag was last cleared. */
int vkvm_timeslice_requested(void);

/**
 * Called right after the request flag is set, on whatever thread MIDP used. A frontend that
 * sleeps in poll() passes a function that writes a wake-up fd; it must not block or take locks.
 * Passing NULL waits until no thread is still running the previous function, so the frontend
 * may close that fd once this returns.
 */
void vkvm_set_timeslice_notify(void (*fn)(void));

/** Clear the request. The driver does this just before running a slice. */
void vkvm_clear_timeslice_request(void);

/**
 * Drive the VM until it finishes.
 *
 * For a bare run. A frontend that already has a frame loop -- libretro -- should not use
 * this; it should run one slice per frame itself, which is the whole reason slave mode
 * is a good fit.
 *
 * @return 0 when the VM finished normally
 */
int vkvm_run_vm_loop(void);

/**
 * Be told about MIDlet state changes (javacall_lifecycle_state_changed).
 *
 * state is a javacall_lifecycle_state, passed as int so this header needs no javacall
 * include. This is how an embedder learns that a pause or resume it asked for with
 * javanotify_pause/_resume actually happened: the request and its completion are separate
 * events, and only MIDP knows when the second one has occurred.
 *
 * One listener; NULL removes it. Called on the thread running the VM slice.
 */
typedef void (*vkvm_lifecycle_listener_fn)(int state, int status, void *user);
void vkvm_set_lifecycle_listener(vkvm_lifecycle_listener_fn fn, void *user);

#endif /* VKVM_LIFECYCLE_H */
