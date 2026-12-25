/*
 * Lifecycle, and the time slice.
 *
 * javacall_schedule_vm_timeslice is the most consequential function in this port, and it
 * is three lines long.
 *
 * The javacall configuration of MIDP runs in SLAVE MODE: the VM does not own the main
 * loop. It runs one slice at a time, and the platform decides when. The protocol is:
 *
 *   javacall_schedule_vm_timeslice()   MIDP: "Java threads are runnable, run me soon"
 *   javanotify_vm_timeslice()          platform: runs one slice. Returns the number of
 *                                      milliseconds until the next one is needed;
 *                                      -1 means "nothing pending, wake me on an event",
 *                                      -2 means the VM has finished.
 *
 * That is exactly the shape of a libretro core: retro_run is called once per frame and
 * must return. The alternative -- master mode, where the VM keeps the thread and the
 * platform is called back -- is what the miniJVM side had to work around, and it is why
 * that core has to attach an external thread and keep every native call short.
 *
 * So: this file is small, and the reason it is small is a design decision by phoneME that
 * happens to suit the target exactly.
 *
 * The flag is written from whichever thread MIDP is on and read by the loop; it is only
 * ever set to 1 here and cleared by the loop, so a lost update costs at most one
 * scheduling round, never correctness. Nothing here blocks -- MIDP calls this while
 * holding its own locks.
 */

#include <javacall_lifecycle.h>

#ifdef VKVM_TRACE_COMMAND_STATE
#include <midpCommandState.h>
#include <suitestore_common.h>
#endif

#include "vkvm_lifecycle.h"

#include <sched.h>
#include <stdio.h>

static volatile int timeslice_requested;

static vkvm_lifecycle_listener_fn lifecycle_listener;
static void                      *lifecycle_listener_user;

void vkvm_set_lifecycle_listener(vkvm_lifecycle_listener_fn fn, void *user) {
    lifecycle_listener      = fn;
    lifecycle_listener_user = user;
}

/* Any thread may call javacall_schedule_vm_timeslice(). The hook pointer is read
 * atomically, and notify_calls counts callers between reading it and returning, so that
 * clearing the hook can wait for them: after vkvm_set_timeslice_notify(NULL) returns, no
 * thread runs the old hook any more and its wake-up fd can be closed. Every access is
 * sequentially consistent: a caller either sees NULL or is counted before the wait. */
static void (*timeslice_notify)(void);
static int notify_calls;

void vkvm_set_timeslice_notify(void (*fn)(void)) {
    __atomic_store_n(&timeslice_notify, fn, __ATOMIC_SEQ_CST);
    if (fn == NULL) {
        while (__atomic_load_n(&notify_calls, __ATOMIC_SEQ_CST) != 0) {
            sched_yield();
        }
    }
}

void javacall_schedule_vm_timeslice(void) {
    void (*notify)(void);

    timeslice_requested = 1;
    __atomic_add_fetch(&notify_calls, 1, __ATOMIC_SEQ_CST);
    notify = __atomic_load_n(&timeslice_notify, __ATOMIC_SEQ_CST);
    /* The hook must be as harmless as the flag: a non-blocking write to a wake-up fd. */
    if (notify != NULL) {
        notify();
    }
    __atomic_sub_fetch(&notify_calls, 1, __ATOMIC_SEQ_CST);
}

int vkvm_timeslice_requested(void) {
    return timeslice_requested;
}

void vkvm_clear_timeslice_request(void) {
    timeslice_requested = 0;
}

/* ------------------------------------------------------------------- state changes */

void javacall_lifecycle_state_changed(javacall_lifecycle_state state,
                                      javacall_result status,
                                      struct javacall_lifecycle_additional_info *additionalInfo) {
    (void) additionalInfo;

    /*
     * Reported, not acted on.
     *
     * A phone uses this to draw a busy indicator, dim a backlight, tell a launcher that
     * the application went away. There is nothing to tell here -- but the transitions are
     * exactly the information that is missing when a MIDlet fails to start, which on this
     * project has repeatedly been diagnosed as "it went black" from a photograph. Printing
     * them costs one line per lifecycle change and makes "did it start" answerable.
     */
    const char *name;

    switch (state) {
    case JAVACALL_LIFECYCLE_MIDLET_STARTED:   name = "started";   break;
    case JAVACALL_LIFECYCLE_MIDLET_PAUSED:    name = "paused";    break;
    case JAVACALL_LIFECYCLE_MIDLET_RESUMED:   name = "resumed";   break;
    case JAVACALL_LIFECYCLE_MIDLET_SHUTDOWN:  name = "shutdown";  break;
    default:                                  name = "?";         break;
    }
    printf("[vkvm] lifecycle: %s (status %d)\n", name, (int) status);
#ifdef VKVM_TRACE_COMMAND_STATE
    /*
     * What MIDP has recorded, seen here rather than after the VM has ended.
     *
     * A single-isolate MIDP switches applications by recording a suite and exiting; the
     * native side is meant to start the VM again on it. Read afterwards, an empty record
     * is ambiguous -- midpGetCommandState() re-initialises to zero if anything has called
     * finalizeCommandState() in between, so "nothing was recorded" and "it was recorded
     * and then cleared" look identical. Read at shutdown, they do not.
     */
    {
        MIDPCommandState *cs = midpGetCommandState();
        if (cs != NULL) {
            printf("[vkvm] at %s: suite=%d last=%d status=%d restarted=%d\n", name,
                   (int) cs->suiteId, (int) cs->lastSuiteId,
                   (int) cs->status, (int) cs->vmRestarted);
        }
    }
#endif
    fflush(stdout);
    if (lifecycle_listener != NULL) {
        lifecycle_listener((int) state, (int) status, lifecycle_listener_user);
    }
}

javacall_result javacall_lifecycle_platform_request(char *urlString) {
    (void) urlString;
    /*
     * MIDlet.platformRequest(). On a phone this hands a URL to the browser or the dialler.
     * There is nothing to hand it to here, and the interface has a defined answer for
     * that, so say it rather than pretending the request succeeded.
     */
    return JAVACALL_CONNECTION_NOT_FOUND;
}
