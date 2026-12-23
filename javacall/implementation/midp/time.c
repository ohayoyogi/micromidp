/*
 * Clocks and timers.
 *
 * Nine functions, and the VM will not run without them: CLDC's OS layer asks this file
 * what time it is before it does anything else, and with upstream's stubs -- which all
 * return JAVACALL_NOT_IMPLEMENTED -- MIDP fails to start a MIDlet with nothing more
 * informative than "The MIDlet suite could not be run."
 *
 * Three separate clocks, which is not redundancy:
 *
 *   wall clock       javacall_time_get_milliseconds_since_1970 -- what
 *                    System.currentTimeMillis() returns. Follows the user setting the
 *                    date, and can therefore go backwards.
 *
 *   monotonic        javacall_time_get_monotonic_clock_counter/frequency -- what the VM
 *                    measures intervals with. Must NOT go backwards, or a timer set for
 *                    "50 ms from now" while the clock jumps back becomes a timer for
 *                    "50 ms after the clock catches up", and every Java thread waiting on
 *                    it stops.
 *
 *   coarse ticks     javacall_time_get_clock_milliseconds -- a cheap millisecond counter.
 *
 * The counter/frequency pair is reported in MICROSECONDS, and the unit is a decision
 * rather than a detail. The VM computes milliseconds as `counter * 1000 / frequency`
 * (Os::monotonic_time_millis), so the counter is multiplied by a thousand before it is
 * divided. CLOCK_MONOTONIC counts from boot, and on a machine that has been up for a
 * month that is already 2.6e15 nanoseconds -- times a thousand is 2.6e18, within a
 * hair of the 9.2e18 that fits in a signed 64-bit value. A device left on for a few
 * months would wrap the multiply and the VM's clock would jump backwards.
 *
 * Microseconds give a thousand times the headroom and still resolve far finer than the
 * millisecond the VM asks for. Nanoseconds buy nothing here: the result is divided down
 * to milliseconds immediately.
 *
 * TIMERS. javacall_time_initialize_timer is the interesting one -- it asks for a callback
 * after N milliseconds, optionally repeating. That means a thread. It is one thread per
 * timer, which is the simple thing rather than the clever thing, and MIDP creates very
 * few of them (the event scheduler holds one; the rest come and go with alarms).
 *
 * The threading rules this file follows are the ones the rest of the port follows, and
 * for the same reason -- pthreads-embedded diverges from glibc while exporting the same
 * symbols, and this project has already lost time to all three of the differences:
 * absolute deadlines only, no recursion, no try-lock spinning.
 */

#include <javacall_time.h>

#include <errno.h>
#include <pthread.h>
#include <stdlib.h>
#include <time.h>

/* ------------------------------------------------------------------------- clocks */

/*
 * On a target with no clock and no threads, the application supplies both.
 *
 * A bare newlib has neither CLOCK_MONOTONIC nor a scheduler: an MCU's notion of time is a
 * hardware counter that only the board's own code knows how to read. So the six clock
 * functions are expressed in terms of one hook the application implements, and the timer
 * -- which exists here as a thread that sleeps and calls back -- is not built at all.
 *
 * What that costs: javacall_time_initialize_timer reports failure, so MIDP has no wall
 * timer. In slave mode the VM is driven by the caller's loop and does not depend on one to
 * make progress, but java.util.Timer and Display.callSerially's delayed forms do. See
 * B-46, which is the same question already open on the Vita.
 */
#include "vkvm_platform.h"
#include "vkvm_log.h"

/*
 * A hosted build keeps its real clock and its real timer even when it is pretending to
 * have no threads. That is what makes VKVM_NO_THREADS bisectable on a desktop: the
 * question "is it the events or the clock" cannot be asked if both change together.
 */
#if defined(VKVM_NO_THREADS) && !defined(VKVM_HOSTED_CLOCK)

/** Milliseconds since boot, from whatever counter the board has. */
extern javacall_int64 vkvm_platform_now_ms(void);

/*
 * A wall clock, from a base fixed when this was built.
 *
 * The board has no calendar and nothing to ask. The first version answered with uptime,
 * which puts the device in January 1970 -- and that is not a harmless approximation:
 * installing a suite failed, on this target and reproducibly on a desktop built the same
 * way, while everything else about the port worked. MIDP dates what it installs and checks
 * what it is given against the clock, so a clock that says 1970 fails those checks without
 * saying which.
 *
 * A build-time constant is not a real clock either, but it is always in the past and never
 * absurd, which is all those checks need. VKVM_EPOCH_MS lets the build set it; the default
 * is 2026-01-01, chosen because a wrong date in the future is worse than a wrong date in
 * the past.
 */
#ifndef VKVM_EPOCH_MS
#define VKVM_EPOCH_MS 1767225600000LL
#endif

javacall_int64 javacall_time_get_milliseconds_since_1970(void) {
    javacall_int64 v = VKVM_EPOCH_MS + vkvm_platform_now_ms();
#if defined(VKVM_TRACE_TIME)
    vkvm_log_printf("[t] ms1970=%ld\n", (long) (v / 1000));
#endif
    return v;
}

javacall_time_seconds javacall_time_get_seconds_since_1970(void) {
    return (javacall_time_seconds) ((VKVM_EPOCH_MS + vkvm_platform_now_ms()) / 1000);
}

javacall_time_milliseconds javacall_time_get_clock_milliseconds(void) {
    javacall_time_milliseconds v = (javacall_time_milliseconds) vkvm_platform_now_ms();
#if defined(VKVM_TRACE_TIME)
    vkvm_log_printf("[t] clock_ms=%d\n", (int) v);
#endif
    return v;
}

/*
 * Microseconds, and a frequency of a million, because that is what the hosted
 * implementation reports and callers are entitled to compare the two.
 *
 * The first version answered in milliseconds with a frequency of 1000. Internally
 * consistent, and still wrong: a caller measuring a short interval gets zero every time,
 * and code that waits for a measured interval to become non-zero waits forever. The
 * resolution here really is a millisecond -- multiplying does not add information -- but
 * the units have to agree with everyone else's.
 */
javacall_int64 javacall_time_get_monotonic_clock_counter(void) {
    javacall_int64 v = vkvm_platform_now_ms() * 1000LL;
#if defined(VKVM_TRACE_TIME)
    vkvm_log_printf("[t] mono=%ld\n", (long) v);
#endif
    return v;
}

javacall_int64 javacall_time_get_monotonic_clock_frequency(void) {
    return 1000000LL;
}

void javacall_time_sleep(javacall_uint64 ms) {
#if defined(VKVM_TRACE_TIME)
    vkvm_log_printf("[t] sleep(%d)\n", (int) ms);
#endif
    /* Through the hook, so the board can idle rather than spin. An earlier version span on
     * the clock here: correct, and full power draw for as long as the MIDlet has nothing
     * to do -- which on a menu is all the time. */
    vkvm_sleep_ms((int) ms);
}

/*
 * Timers, on a target with no thread to run them on.
 *
 * These are not optional, which the first version of this file assumed. The VM itself asks
 * for one at startup -- Os::start_ticks in cldc/src/vm/os/javacall/OS_javacall.cpp -- and
 * refuses to run if it cannot have it: real_time_tick is how CLDC knows time has passed,
 * so thread switching and Thread.sleep are built on it. Returning FAIL there produced a VM
 * that initialised, started, and ended in one timeslice, on this board and reproducibly on
 * a desktop built the same way.
 *
 * With one thread there is nowhere to run a callback from except the loop that drives the
 * VM, so that is where they run: the application calls vkvm_timers_poll() between slices
 * and anything due fires. Late rather than never, and never re-entrant.
 */
#define MAX_TIMERS 4

static struct {
    int                    in_use;
    int                    suspended;
    javacall_int64         due_ms;
    int                    period_ms;
    javacall_bool          cyclic;
    javacall_callback_func func;
} timers[MAX_TIMERS];

javacall_result javacall_time_initialize_timer(int wakeupInMilliSecondsFromNow,
                                               javacall_bool cyclic,
                                               javacall_callback_func func,
                                               javacall_handle *handle) {
    int i;

    if (func == NULL || handle == NULL) {
        return JAVACALL_FAIL;
    }
    for (i = 0; i < MAX_TIMERS; i++) {
        if (timers[i].in_use) {
            continue;
        }
        timers[i].in_use    = 1;
        timers[i].suspended = 0;
        timers[i].period_ms = (wakeupInMilliSecondsFromNow > 0)
                              ? wakeupInMilliSecondsFromNow : 1;
        timers[i].due_ms    = vkvm_platform_now_ms() + timers[i].period_ms;
        timers[i].cyclic    = cyclic;
        timers[i].func      = func;
        *handle = (javacall_handle) &timers[i];
        return JAVACALL_OK;
    }
    return JAVACALL_FAIL;
}

javacall_result javacall_time_finalize_timer(javacall_handle handle) {
    int i;

    for (i = 0; i < MAX_TIMERS; i++) {
        if ((javacall_handle) &timers[i] == handle) {
            timers[i].in_use = 0;
            return JAVACALL_OK;
        }
    }
    return JAVACALL_FAIL;
}

void javacall_time_suspend_ticks(javacall_handle handle) {
    int i;

    for (i = 0; i < MAX_TIMERS; i++) {
        if ((javacall_handle) &timers[i] == handle) {
            timers[i].suspended = 1;
        }
    }
}

void javacall_time_resume_ticks(javacall_handle handle) {
    int i;

    for (i = 0; i < MAX_TIMERS; i++) {
        if ((javacall_handle) &timers[i] == handle) {
            timers[i].suspended = 0;
            /* Re-armed from now, not from whenever it was suspended: catching up on the
             * ticks missed while the VM was asleep would run them all at once. */
            timers[i].due_ms = vkvm_platform_now_ms() + timers[i].period_ms;
        }
    }
}

javacall_int64 vkvm_timers_next_due(void) {
    javacall_int64 next = -1;
    javacall_int64 now = vkvm_platform_now_ms();
    int i;

    for (i = 0; i < MAX_TIMERS; i++) {
        if (timers[i].in_use && !timers[i].suspended &&
            (next < 0 || timers[i].due_ms < next)) {
            next = timers[i].due_ms;
        }
    }
    return next < 0 ? -1 : (next > now ? next - now : 0);
}

void vkvm_timers_poll(void) {
    javacall_int64 now = vkvm_platform_now_ms();
    int i;

    for (i = 0; i < MAX_TIMERS; i++) {
        if (!timers[i].in_use || timers[i].suspended || now < timers[i].due_ms) {
            continue;
        }
        if (timers[i].cyclic) {
            timers[i].due_ms = now + timers[i].period_ms;
        } else {
            timers[i].in_use = 0;
        }
        timers[i].func((javacall_handle) &timers[i]);
    }
}

/* Wanted whatever the threading story is: MIDP asks every target for a zone. See the
 * hosted implementation below for why it is GMT. */
char *javacall_time_get_local_timezone(void) {
    return (char *) "GMT";
}

#else

javacall_int64 javacall_time_get_milliseconds_since_1970(void) {
    struct timespec ts;

    clock_gettime(CLOCK_REALTIME, &ts);
    return (javacall_int64) ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

javacall_time_seconds javacall_time_get_seconds_since_1970(void) {
    struct timespec ts;

    clock_gettime(CLOCK_REALTIME, &ts);
    return (javacall_time_seconds) ts.tv_sec;
}

javacall_time_milliseconds javacall_time_get_clock_milliseconds(void) {
    struct timespec ts;

    /* Monotonic, not realtime: this is used for "how long since", and the wall clock
     * moving under it produces intervals that are negative or hours long. */
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (javacall_time_milliseconds) (ts.tv_sec * 1000 + ts.tv_nsec / 1000000);
}

javacall_int64 javacall_time_get_monotonic_clock_counter(void) {
    struct timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (javacall_int64) ts.tv_sec * 1000000LL + ts.tv_nsec / 1000;
}

javacall_int64 javacall_time_get_monotonic_clock_frequency(void) {
    return 1000000LL;
}

void javacall_time_sleep(javacall_uint64 ms) {
    struct timespec ts;

    ts.tv_sec  = (time_t) (ms / 1000);
    ts.tv_nsec = (long) ((ms % 1000) * 1000000L);
    /* Loop: a signal cuts the sleep short, and returning early from here makes a
     * "sleep 100ms" into a busy wait for whatever is polling around it. */
    while (nanosleep(&ts, &ts) == -1 && errno == EINTR) {
        /* ts now holds the remainder */
    }
}

char *javacall_time_get_local_timezone(void) {
    /*
     * MIDP hands this straight to java.util.TimeZone.getTimeZone(), which understands
     * "GMT+09:00" and the Olson names. Returning the host's zone would be nicer, but
     * getting it portably means either an environment variable that is often unset or
     * reading /etc/localtime, and neither exists on the targets this is heading for.
     *
     * UTC is the honest answer for a device with no configured zone, and it is what the
     * user-visible clock will show until there is somewhere to configure one.
     */
    return (char *) "GMT";
}

/* ------------------------------------------------------------------------- timers */

typedef struct {
    pthread_t              thread;
    pthread_mutex_t        mutex;
    pthread_cond_t         cond;
    javacall_callback_func func;
    int                    interval_ms;
    int                    cyclic;
    int                    cancelled;
    int                    suspended;
} Timer;

static void deadline_after(struct timespec *ts, int millis) {
    /* Absolute, against CLOCK_REALTIME, because that is what pthread_cond_timedwait
     * takes. Handing it a duration is the bug this project found in miniJVM (patch 8):
     * on glibc it degenerated into a spin and looked fine; on the device it expired
     * immediately because the value was read as a date in 1970. */
    clock_gettime(CLOCK_REALTIME, ts);
    ts->tv_sec  += millis / 1000;
    ts->tv_nsec += (long) (millis % 1000) * 1000000L;
    if (ts->tv_nsec >= 1000000000L) {
        ts->tv_nsec -= 1000000000L;
        ts->tv_sec  += 1;
    }
}

static void *timer_thread(void *arg) {
    Timer *t = (Timer *) arg;

    for (;;) {
        struct timespec deadline;
        int fired = 0;

        pthread_mutex_lock(&t->mutex);
        deadline_after(&deadline, t->interval_ms);
        while (!t->cancelled) {
            if (pthread_cond_timedwait(&t->cond, &t->mutex, &deadline) == ETIMEDOUT) {
                /* Suspended timers keep counting down and simply do not fire, which is
                 * what suspend/resume means here -- not "stop the clock" but "do not
                 * disturb the VM while it is paused". */
                fired = !t->suspended;
                break;
            }
            /* Otherwise: a spurious wake, or a cancel. Loop and re-check. */
        }
        if (t->cancelled) {
            pthread_mutex_unlock(&t->mutex);
            break;
        }
        pthread_mutex_unlock(&t->mutex);

        if (fired && t->func != NULL) {
            /*
             * Called with no lock held. The callback goes into MIDP, which takes its own
             * locks and can call back into this port; holding t->mutex across it is a
             * lock ordering waiting to invert.
             */
            t->func((javacall_handle) t);
        }
        if (!t->cyclic) {
            break;
        }
    }
    return NULL;
}

javacall_result javacall_time_initialize_timer(int wakeupInMilliSecondsFromNow,
                                               javacall_bool cyclic,
                                               javacall_callback_func func,
                                               javacall_handle *handle) {
    Timer *t;

    if (handle == NULL || wakeupInMilliSecondsFromNow < 0) {
        return JAVACALL_FAIL;
    }
    *handle = NULL;

    t = (Timer *) calloc(1, sizeof(Timer));
    if (t == NULL) {
        return JAVACALL_FAIL;
    }
    t->func        = func;
    t->interval_ms = wakeupInMilliSecondsFromNow;
    t->cyclic      = (cyclic == JAVACALL_TRUE);

    if (pthread_mutex_init(&t->mutex, NULL) != 0) {
        free(t);
        return JAVACALL_FAIL;
    }
    if (pthread_cond_init(&t->cond, NULL) != 0) {
        pthread_mutex_destroy(&t->mutex);
        free(t);
        return JAVACALL_FAIL;
    }
    if (pthread_create(&t->thread, NULL, timer_thread, t) != 0) {
        pthread_cond_destroy(&t->cond);
        pthread_mutex_destroy(&t->mutex);
        free(t);
        return JAVACALL_FAIL;
    }

    *handle = (javacall_handle) t;
    return JAVACALL_OK;
}

javacall_result javacall_time_finalize_timer(javacall_handle handle) {
    Timer *t = (Timer *) handle;

    if (t == NULL) {
        return JAVACALL_FAIL;
    }

    pthread_mutex_lock(&t->mutex);
    t->cancelled = 1;
    pthread_cond_signal(&t->cond);
    pthread_mutex_unlock(&t->mutex);

    /* Joined, not detached. The callback may still be running, and freeing the struct
     * out from under it is a use-after-free that shows up as a corrupted timer somewhere
     * else entirely. */
    pthread_join(t->thread, NULL);

    pthread_cond_destroy(&t->cond);
    pthread_mutex_destroy(&t->mutex);
    free(t);
    return JAVACALL_OK;
}

void javacall_time_suspend_ticks(javacall_handle handle) {
    Timer *t = (Timer *) handle;

    if (t == NULL) {
        return;
    }
    pthread_mutex_lock(&t->mutex);
    t->suspended = 1;
    pthread_mutex_unlock(&t->mutex);
}

void javacall_time_resume_ticks(javacall_handle handle) {
    Timer *t = (Timer *) handle;

    if (t == NULL) {
        return;
    }
    pthread_mutex_lock(&t->mutex);
    t->suspended = 0;
    pthread_mutex_unlock(&t->mutex);
}

#endif /* VKVM_NO_THREADS */
