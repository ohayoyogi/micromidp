/*
 * The second core, and the one rule that makes it safe.
 *
 * Both MCU targets have two cores and use one. This is the contract for the other: who may
 * start it, what may run on it, and -- the part that matters -- how anything it learns gets
 * back to the VM.
 *
 * THE RULE: NOTHING ON CORE 1 MAY CALL INTO MIDP. NOT ONCE.
 *
 * No javanotify_*, no javacall_*, no midp_*. This is not caution, it is a measured fact
 * about this build. MIDP guards its event queue with midp_waitAndLockEventQueue()
 * (midpEvents.c:500), which reaches javacall_wait_and_lock_event_queue(), which is our
 * events.c -- and there, under VKVM_NO_THREADS, the mutex is
 *
 *     #define vkvm_mutex_lock(m)      ((void) (m), 0)
 *
 * a no-op, because until now there has only ever been one core. So a core-1 task posting a
 * key or an end-of-media event races the VM's own dequeue with nothing in between: two
 * writers to eventIn, numEvents incremented from both sides. It will not fault. It will
 * lose events, and much later it will deliver one twice or read a half-written MidpEvent,
 * and the symptom will be somewhere else entirely.
 *
 * Making that mutex real is NOT the fix. The queue is one of several things MIDP assumes a
 * single mutator for, and the VM's own heap -- a mark-sweep-COMPACT heap, in which objects
 * move -- is another. Locking the queue would remove the symptom that is easy to see and
 * leave the ones that are not.
 *
 * So core 1 publishes to the mailbox below, and core 0 drains it inside the slice loop,
 * where MIDP is already the only thing running. One writer, one reader, no lock needed --
 * and every javanotify_* call still happens on the core that owns the VM.
 *
 * WHY A SHARED RUNTIME RATHER THAN ONE LAUNCH PER FEATURE
 *
 * On an RP2350 there is exactly one core 1 and multicore_launch_core1() can be called once.
 * Audio, the heartbeat and key sampling cannot each own it. So they register here and share
 * it cooperatively. On an ESP32-S3 they could have been separate FreeRTOS tasks pinned to
 * core 1, but they are not: one shape for both boards means a feature is written once and
 * the difference stays inside this file's implementation, which is the whole premise of
 * this project's port layer.
 */

#ifndef VKVM_CORE1_H
#define VKVM_CORE1_H

#include "javacall_defs.h"
#include "javacall_keypress.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * A job on core 1.
 *
 * Called every period_us, forever, and it MUST return: the loop is cooperative, so a job
 * that blocks stops the heartbeat and starves the audio sink. Anything that needs to wait
 * should return and pick up where it left off, keeping its state in *user.
 *
 * period_us is a floor, not a guarantee. If the jobs together take longer than the shortest
 * period, they all slip -- which is why the audio sink is expected to be the only job with
 * a period under a millisecond, and why vkvm_core1_stats() reports overruns rather than
 * leaving them to be inferred from a symptom.
 */
typedef void (*vkvm_core1_fn)(void *user);

/*
 * Bring up core 1. Returns 0 on success, -1 if the platform has no second core -- which is
 * a legitimate answer, not a failure: the libretro target is a single process and every
 * caller here must work when this returns -1.
 *
 * When there is no second core, registered jobs are run from vkvm_core1_poll() on the VM
 * core instead. That is worse (the deadline is now at the mercy of the interpreter) but it
 * is correct, and it means one code path builds everywhere.
 */
int vkvm_core1_start(void);

/*
 * Register a job. Must be called before vkvm_core1_start(); the job list is fixed once the
 * core is running, so that the loop needs no lock to read it.
 *
 * name is for vkvm_core1_stats() and for the failure message if the table is full. Returns
 * 0, or -1 if there is no room (VKVM_CORE1_MAX_JOBS).
 */
int vkvm_core1_add(vkvm_core1_fn fn, void *user, unsigned period_us, const char *name);

#define VKVM_CORE1_MAX_JOBS 4

/*
 * Run the jobs once. Called from the VM's slice loop, and does nothing when core 1 is
 * running -- it exists for the single-core fallback, so that callers do not branch.
 */
void vkvm_core1_poll(void);

/*
 * Whether core 1 took the jobs.
 *
 * The caller that needs this is the slice loop's heartbeat: beating from both cores would
 * be twice the rate and would hide the failure the heartbeat exists to show.
 */
int vkvm_core1_running(void);

/*
 * Give up on core 1 and move the jobs back to vkvm_core1_poll(). Irreversible.
 *
 * ADDED TO A FROZEN INTERFACE, DELIBERATELY, AND THIS IS THE REASON.
 *
 * On the RP2350 a running core 1 must be parkable, because the flash cannot be read while
 * it is being written and "read the flash" includes fetching core 1's next instruction.
 * The SDK calls that fatal rather than slow. Everything in this file assumed the parking
 * works; on hardware it worked at startup and then stopped, and there was no way back --
 * every subsequent write failed, which on a board whose suite store is flash means it
 * cannot install or save anything.
 *
 * A core 1 that cannot be parked is worse than no core 1, so there has to be a way to
 * withdraw it. After this the jobs run on the VM core, which is the fallback this file was
 * built with from the start, and nothing else changes.
 *
 * On platforms with no second core this does nothing, since there was nothing to withdraw.
 */
void vkvm_core1_stop(void);

/*
 * The most core 1's stack has ever been, in bytes, or -1 where this layer does not own the
 * stack (a platform whose scheduler allocates it).
 *
 * ALSO AN ADDITION TO A FROZEN INTERFACE, AND FOR THE SAME INCIDENT. Core 1's stack turned
 * out to be inside core 0's, so core 0 overwrote it and core 1 vanished -- silently, with
 * the first complaint arriving from MIDP, about a file. There is now a check that refuses
 * that arrangement outright, but the general shape of the failure is "core 1 died and
 * nothing said why", and a high-water mark is the cheapest thing that would name it.
 *
 * Measured from a painted stack, so it is what actually happened rather than what the call
 * graph predicts.
 */
int vkvm_core1_stack_used(void);

/*
 * The mailbox: core 1 -> core 0.
 *
 * Single producer, single consumer, fixed ring, no lock. A full ring drops the newest and
 * counts it, because the alternative is blocking core 1, and a dropped keypress is a
 * smaller failure than a stalled audio buffer.
 */
typedef enum {
    VKVM_MSG_KEY,           /* a.key / a.press: sampled on core 1, delivered on core 0 */
    VKVM_MSG_MEDIA_END,     /* a.player: the synth reached the end of a clip */
    VKVM_MSG_STALL          /* a.ms: the VM has not run for this long. Diagnostic only. */
} vkvm_msg_type;

typedef struct {
    vkvm_msg_type type;
    int           a;
    int           b;
} vkvm_msg;

/* Core 1 only. Returns 0, or -1 if the ring was full. */
int vkvm_mailbox_post(const vkvm_msg *m);

/*
 * Core 0 only, from the slice loop, beside vkvm_timers_poll(). This is where javanotify_*
 * is finally called -- see the rule at the top of this file.
 */
void vkvm_mailbox_drain(void);

/*
 * A key, from whichever core sampled it.
 *
 * Posts to the mailbox when core 1 is running and delivers straight to MIDP when it is
 * not, so that the debounce in keys_gpio.c does not have to know where it is executing.
 * Added alongside the frozen interface rather than inside it: the contract above is about
 * the mailbox, and this is the one convenience that keeps a caller from having to branch.
 */
void vkvm_key_emit(int key, int pressed);

/*
 * What core 1 actually did, for the same reason the panel transfer is timed: a second core
 * that silently missed every deadline looks exactly like one that is working.
 *
 * overruns  jobs that were late (the loop took longer than the shortest period)
 * dropped   mailbox posts lost to a full ring
 * Any argument may be NULL.
 */
void vkvm_core1_stats(unsigned long long *iterations,
                      unsigned long long *overruns,
                      unsigned long long *dropped);

#ifdef __cplusplus
}
#endif

#endif /* VKVM_CORE1_H */
