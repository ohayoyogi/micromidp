/*
 * Where the VM was when it stopped.
 *
 * WHY THIS EXISTS
 *
 * A board whose VM has stopped and a board whose VM is merely slow look identical from a
 * serial cable, and this project has now paid for that twice in one week: once as "seems
 * stuck" with no way to tell, and once as a panel transfer that was blocking for 27ms a
 * frame and looked like a hang. The heartbeat answers the first half -- is the MACHINE
 * alive -- because it runs on core 1 and does not stop when the VM does. It says nothing
 * about WHERE the VM stopped.
 *
 * This is the other half. Core 0 drops a word at each place it might not come back from,
 * and core 1 -- which is still running, by construction -- notices when the count stops
 * moving and prints the last word. "timeslice" and "panel reap" are different bugs.
 *
 * THE FROZEN MAILBOX ALREADY RESERVED THIS. vkvm_core1.h defines VKVM_MSG_STALL as "the VM
 * has not run for this long. Diagnostic only." -- and nothing ever posted one, because the
 * drain that would print it runs on the core that is stuck. So core 1 prints directly.
 * That is a rule broken on purpose and only this far: printing is not calling MIDP.
 *
 * COST: one store to a volatile pointer and one increment, at places that are already
 * doing a system call or a DMA. Nothing here allocates, locks or formats.
 */

#ifndef VKVM_WATCHDOG_H
#define VKVM_WATCHDOG_H

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Core 0 only. `where` must be a string LITERAL or otherwise immortal -- core 1 reads it
 * long after the call, possibly while core 0 is somewhere else entirely, so a pointer to
 * anything with a lifetime is a way to turn a stall report into a crash.
 */
void vkvm_vm_mark(const char *where);

/*
 * Registered as a core-1 job by whoever starts core 1. Says nothing until the mark count
 * has stood still for several seconds, and then says it once -- a watchdog that repeats is
 * a watchdog people stop reading.
 */
void vkvm_vm_stall_watch(void *user);

#ifdef __cplusplus
}
#endif

#endif /* VKVM_WATCHDOG_H */
