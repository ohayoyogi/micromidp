/*
 * Process-level start and stop, plus the instruction-cache hook.
 *
 * javacall_os_initialize runs before anything else in the VM and javacall_os_dispose
 * after everything. On a target that has to bring up hardware -- a display, a filesystem
 * mount -- this is where it happens. Here there is nothing to do, and saying so
 * explicitly is better than an empty function that reads like an oversight.
 *
 * javacall_os_flush_icache is only ever called by the dynamic compiler, after it writes
 * code and before it jumps to it. It is a no-op in this build for a concrete reason and
 * not by omission: the compiler is off (ENABLE_COMPILER 0, C interpreter), so nothing
 * writes executable memory. It stops being a no-op the moment the ARM/Thumb-2 JIT is
 * turned on -- see B-18 -- and on that day this function is the difference between
 * running and executing whatever was in the cache before.
 */

#include <javacall_os.h>

#include "vkvm_platform.h"

#include <errno.h>
#include <time.h>

void javacall_os_initialize(void) {
    /* Nothing to bring up here. See the file comment. */
}

void javacall_os_dispose() {
    /* Nothing to tear down here. */
}

void javacall_os_flush_icache(unsigned char *address, int size) {
    (void) address;
    (void) size;

    /*
     * Deliberately empty while the compiler is disabled.
     *
     * When the JIT is enabled this must actually flush, or the CPU will execute stale
     * instructions from a cache line the compiler just overwrote -- a failure that
     * appears as a crash in unrelated code, at a different place each run.
     *
     * On gcc targets __builtin___clear_cache(begin, end) is the portable spelling;
     * on the Vita the ScePower/kernel equivalent is sceKernelSyncVMDomain, which the
     * executable-memory allocator has to be paired with anyway.
     */
}

/*
 * One sleep for the whole port. See vkvm_platform.h for why it is not just nanosleep.
 */
void vkvm_sleep_ms(int ms) {
    if (ms <= 0) {
        return;
    }
#if defined(VKVM_NO_THREADS)
    vkvm_platform_sleep_ms(ms);
#else
    {
        struct timespec ts;

        ts.tv_sec  = (time_t) (ms / 1000);
        ts.tv_nsec = (long) ((ms % 1000) * 1000000L);
        /* Loop: a signal cuts the sleep short, and returning early turns a sleep into a
         * busy wait for whatever is polling around it. */
        while (nanosleep(&ts, &ts) == -1 && errno == EINTR) {
        }
    }
#endif
}

#if defined(VKVM_NO_THREADS) && defined(VKVM_HOSTED_HOOKS)
/*
 * The platform hooks, for a HOSTED build that is pretending to be a bare one.
 *
 * Not for any real target: a board supplies its own. This exists so the desktop can be
 * built with VKVM_NO_THREADS and run under a debugger, which is the only practical way to
 * find out why something that works on a Vita does not work on an RP2350 -- the difference
 * between them is these flags, not the instruction set.
 */
javacall_int64 vkvm_platform_now_ms(void) {
    static javacall_int64 base;
    struct timespec ts;
    javacall_int64 now;

    clock_gettime(CLOCK_MONOTONIC, &ts);
    now = (javacall_int64) ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
    /*
     * Since this PROGRAM started, not since the machine did -- which is what the hook
     * promises and what a board's counter does.
     *
     * The first version returned CLOCK_MONOTONIC directly. On a machine that has been up
     * for weeks that is billions of milliseconds, and javacall_time_milliseconds is 32
     * bits, so it arrived at MIDP as a large negative number. It showed up as the
     * timestamp on every log line -- "-1996813074 - AMS - ERROR" -- which is exactly the
     * sort of thing that is visible in every message and read by nobody.
     */
    if (base == 0) {
        base = now;
    }
    return now - base;
}

void vkvm_platform_sleep_ms(int ms) {
    struct timespec ts;

    ts.tv_sec  = ms / 1000;
    ts.tv_nsec = (long) (ms % 1000) * 1000000L;
    while (nanosleep(&ts, &ts) == -1 && errno == EINTR) {
    }
}
#endif

#if !defined(VKVM_NO_THREADS)
/* Where there are threads, the timers run on one and there is nothing to poll. */
void vkvm_timers_poll(void) {
}

/* Their callbacks post events, and posting an event asks for a slice (and wakes the loop). */
javacall_int64 vkvm_timers_next_due(void) {
    return -1;
}
#endif
