/*
 * The process entry point, and the slave-mode loop.
 *
 * In the javacall configuration MIDP does not supply main(): the platform does. That is
 * not an oddity of this port -- upstream's stub main() is
 *
 *     int main(void) { javacall_initialize_configurations(); return 1; }
 *
 * which is why a stubs-only build reads its properties file and exits 1 without a word.
 * Diagnosing that took a strace; it is written down here so it does not have to be
 * diagnosed twice.
 *
 * What a real main has to do:
 *
 *   1. load the properties
 *   2. JVM_Initialize()
 *   3. javanotify_start_java_with_arbitrary_args(argc, argv)   -- starts the VM, returns
 *   4. drive javanotify_vm_timeslice() until it says the VM is done
 *
 * Step 4 is the part worth understanding. See vkvm_lifecycle.h: the VM runs one slice per
 * call and tells the caller how long it may wait before the next one. This binary exists
 * to make the port runnable and measurable on a desktop; the libretro core will do step 4
 * from retro_run instead, one slice per frame, and will not use this file at all.
 *
 * The arguments are passed straight through to runMidlet, so this behaves like the
 * runMidlet of any other configuration:
 *
 *     runMidlet -1                       the application manager
 *     runMidlet <suiteId> <class>        one MIDlet of an installed suite
 */

#include <javacall_lifecycle.h>
#include <javacall_properties.h>

#include "vkvm_net.h"
#include "vkvm_font.h"
#include "../common/font_japanese_pack.h"
#include "vkvm_input.h"
#include "vkvm_lifecycle.h"
#include "vkvm_platform.h"

#if !defined(VKVM_NO_THREADS)
#include <pthread.h>
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* From the VM. Declared rather than included: jvm.h belongs to the CLDC build and drags
 * in its whole configuration, and this is the only symbol needed from it. */
extern void JVM_Initialize(void);

/*
 * MIDP sets this. It is not ours -- upstream's stub main.c defines it too, and the slave
 * mode port refers to it -- so it has to keep existing when this file replaces that one.
 */
int lifecycle_shutdown_event;

/*
 * Sleep, but wake early if MIDP asks for a slice.
 *
 * The VM says "nothing to do for N milliseconds", and then a key arrives. Sleeping the
 * full N would add up to N milliseconds of input latency to every keypress, which on a
 * -1 (wait indefinitely) would be forever. Polling the request flag in short steps is
 * crude, and it is deliberate: a condition variable here would have to be shared with
 * javacall_schedule_vm_timeslice, which MIDP calls while holding its own locks, and this
 * project has already paid for lock inversions in exactly that position.
 *
 * The libretro core does not have this problem at all -- it runs a slice per frame and
 * never sleeps.
 */
static void wait_for_work(long millis) {
    const long step = 5;
    long waited = 0;

    while (millis < 0 || waited < millis) {
        /*
         * The network, HERE as well as at the top of the loop, and this is not belt and
         * braces -- without it the VM deadlocks.
         *
         * When every Java thread is blocked on a socket, MIDP has nothing to run and says
         * "wait indefinitely". The only thing that can end that wait is a socket event,
         * and the only thing that produces one is this poll. Polling solely before
         * javanotify_vm_timeslice() means the loop never reaches the poll again once it
         * is inside this wait, so the event is never posted and the wait never ends.
         *
         * It cost an afternoon because it is not reproducible: any other runnable thread
         * -- a Timer, a repaint -- makes MIDP ask for a short wait instead, the loop comes
         * round, and the request goes through. A MIDlet that does nothing but fetch hits
         * it, and where it stops moves from run to run.
         */
        vkvm_net_poll();
        if (vkvm_timeslice_requested()) {
            return;
        }
        vkvm_sleep_ms((int) step);
        waited += step;
    }
}

int vkvm_run_vm_loop(void) {
    for (;;) {
        javacall_int64 next;

        /*
         * The network's pending work, on this thread and only this thread. See
         * vkvm_net.h: the slave-mode event queue has no locking, so the events a poll
         * produces cannot be posted from anywhere else. A no-op where no network
         * implementation is compiled in, which is most targets.
         */
        vkvm_net_poll();
        vkvm_clear_timeslice_request();
        next = javanotify_vm_timeslice();

        if (next == -2) {
            /* Finished. Calling again would run the VM after it has torn itself down. */
            return 0;
        }
        if (next == 0) {
            /* More to do immediately: do not sleep, or a busy MIDlet runs at the
             * granularity of the sleep instead of the CPU. */
            continue;
        }
        wait_for_work((long) next);
    }
}

/*
 * The scripted-keystroke helper needs a thread, and one target has none.
 *
 * It is a debugging aid -- VKVM_TEST_KEYS makes an unattended run press keys -- and it is
 * also, as it happens, the only thread this port ever creates. On a target with no
 * scheduler it is compiled out rather than emulated: a device being debugged over a single
 * serial line has better ways to receive a keystroke than a script, and pretending
 * otherwise would put a thread into the one build whose whole argument is that it needs
 * none.
 */
#if !defined(VKVM_NO_THREADS)

/*
 * Scripted keys, for a machine with no keyboard attached to the framebuffer.
 *
 *     VKVM_TEST_KEYS=5,1,-6   press and release those keys, one per second, starting a
 *                             few seconds in
 *
 * The values are javacall_key: '0'-'9', '*', '#' as their ASCII codes, and the negative
 * constants from javacall_keypress.h (-1 up ... -6 soft1, -13 game A). They are not
 * scan codes and not characters -- javacall_key is already the J2ME key.
 *
 * This exists because input cannot otherwise be tested here: there is no keyboard on the
 * framebuffer console, and the alternative -- asking the person with the hardware -- is
 * the slow loop this whole armhf-on-desktop arrangement is meant to avoid. The libretro
 * test frontend has the same facility for the same reason (VITAKVM_COMBO_AT).
 *
 * The delay before the first key is deliberate and generous: MIDP has to finish starting
 * and the MIDlet has to reach its first paint, or the events are delivered to a display
 * that does not exist yet and are silently dropped.
 */
static void *test_keys_thread(void *arg) {
    char *spec = (char *) arg;
    char *p = spec;
    struct timespec ts;

    ts.tv_sec  = 8;
    ts.tv_nsec = 0;
    nanosleep(&ts, NULL);

    while (*p != '\0') {
        char *end;
        long key = strtol(p, &end, 10);

        if (end == p) {
            break;              /* not a number: stop rather than spin */
        }
        printf("[vkvm] test key %ld\n", key);
        fflush(stdout);
        vkvm_tap_key((javacall_key) key);

        p = (*end == ',') ? end + 1 : end;

        ts.tv_sec  = 1;
        ts.tv_nsec = 0;
        nanosleep(&ts, NULL);
    }

    free(spec);
    return NULL;
}

static void start_test_keys(void) {
    const char *spec = getenv("VKVM_TEST_KEYS");
    pthread_t   thread;
    char       *copy;

    if (spec == NULL || *spec == '\0') {
        return;
    }
    copy = strdup(spec);
    if (copy == NULL) {
        return;
    }
    if (pthread_create(&thread, NULL, test_keys_thread, copy) != 0) {
        free(copy);
        return;
    }
    pthread_detach(thread);
}

#else

static void start_test_keys(void) {
}

#endif /* !VKVM_NO_THREADS */

/*
 * Announced before each step, not after.
 *
 * The last line printed then names where it stopped, which is the only thing that works
 * when the failure is a silent exit or a hang -- and this port has already produced one
 * of each. The same rule is why the ESP32 spike prints STAGE before every stage.
 */
static void stage(const char *what) {
    printf("[vkvm] %s\n", what);
    fflush(stdout);
}

int main(int argc, char *argv[]) {
    stage("loading properties");
    if (javacall_initialize_configurations() != JAVACALL_OK) {
        fprintf(stderr,
                "[vkvm] could not load jwc_properties.ini.\n"
                "       It is looked up relative to the current directory, so run this\n"
                "       from the directory that holds it (output/bin/arm).\n");
        return 1;
    }

    /* A font, if one was pointed at. Without it MIDP keeps its own 256-glyph bitmap
     * font, which is readable English and no Japanese -- see vkvm_font.h for why that is
     * the right default rather than a limitation to work around. */
    {
        const char *jp = getenv("VKVM_JAPANESE_FONT");
        const char *hex = getenv("VKVM_FONT_HEX");
        if (jp != NULL && *jp != '\0') {
            vkvm_font_install_bitmap(vkvm_font_japanese_default_pack(jp));
            stage(vkvm_font_load_japanese(jp) ? "Japanese bitmap font loaded" : "Japanese bitmap font disabled");
#ifdef VKVM_JAPANESE_FONT_PROFILE
        } else if (vkvm_font_install_bitmap(vkvm_font_japanese_default_pack(VKVM_JAPANESE_FONT_PROFILE)),
                   vkvm_font_load_japanese(VKVM_JAPANESE_FONT_PROFILE)) {
            stage("Japanese bitmap font loaded from build profile");
#endif
        } else if (hex != NULL && *hex != '\0') {
            stage(vkvm_font_load_unifont(hex) ? "font loaded" : "font NOT loaded");
        }
    }

    stage("JVM_Initialize");
    JVM_Initialize();

    /* argv[0] has to survive: runMidlet's own option parser expects to skip it. */
    stage("starting MIDP");
    javanotify_start_java_with_arbitrary_args(argc, argv);

    start_test_keys();

    stage("driving time slices");
    return vkvm_run_vm_loop();
}
