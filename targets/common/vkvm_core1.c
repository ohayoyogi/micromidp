/*
 * The second core: a shared cooperative runtime, a mailbox, and a fallback for machines
 * that have not got one. The contract and the reasoning are in vkvm_core1.h; this is the
 * implementation of it, and the only file where the two boards differ on the subject.
 *
 * WHAT RUNS HERE AND WHAT DOES NOT
 *
 * Jobs. Short ones, that return. The loop is cooperative, so a job that blocks stops the
 * heartbeat and starves anything else registered.
 *
 * THE AUDIO PUMP IS A JOB ON THE RP2350 AND IS NOT ONE ON THE ESP32-S3, and the difference
 * is not a preference. ESP-IDF's i2s_channel_write() blocks until the DMA has room, which
 * is how it paces itself, so on that board the pump is its own task. The RP2350 driver is
 * written the other way round -- two DMA channels chained to each other, and a refill that
 * asks "is a buffer free?" and returns either way -- so it fits here, and being here is
 * what keeps it running while the VM is stopped for a collection.
 *
 * The two arrive at the same contract (vkvm_audio.h) by different routes, which is the
 * point of having the contract.
 *
 * NOTHING HERE CALLS MIDP. The jobs publish to the mailbox and core 0 drains it from the
 * slice loop, where MIDP is already the only thing running. See the top of vkvm_core1.h
 * for why making the event queue's mutex real is not an alternative.
 *
 * THE SINGLE-CORE CASE IS NOT AN AFTERTHOUGHT. vkvm_core1_start() returning -1 is a
 * legitimate answer -- the libretro target is one process, and a board may register no jobs
 * at all. Registered jobs then run from vkvm_core1_poll() on the VM core. The deadline is
 * at the mercy of the interpreter, which is worse, and it is correct, and one code path
 * builds everywhere.
 */

#include "vkvm_core1.h"

#include "vkvm_input.h"      /* vkvm_send_key: the only MIDP call here, on core 0 */
#include "vkvm_keys.h"
#include "vkvm_log.h"
#include "vkvm_watchdog.h"

#include <stddef.h>
#include <string.h>

#if defined(ESP_PLATFORM)
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_timer.h"
#define NOW_US() ((unsigned long long) esp_timer_get_time())
#elif defined(PICO_ON_DEVICE) || defined(PICO_SDK_VERSION_MAJOR)
#include "pico/stdlib.h"
#include "pico/multicore.h"
/* For the lockout self-test in vkvm_core1_start(). The lockout is only half of the
 * arrangement; targets/rp2350/src/lfs_flash.c is the other. */
#include "pico/flash.h"
#define NOW_US() ((unsigned long long) time_us_64())
#else
#include <time.h>
static unsigned long long host_now_us(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (unsigned long long) ts.tv_sec * 1000000ull + (unsigned) (ts.tv_nsec / 1000);
}
#define NOW_US() host_now_us()
#endif

typedef struct {
    vkvm_core1_fn      fn;
    void              *user;
    unsigned           period_us;
    const char        *name;
    unsigned long long next_us;
} job;

static job      jobs[VKVM_CORE1_MAX_JOBS];
static int      njobs;
static int      running;          /* core 1 really is running; poll() is then a no-op */

static unsigned long long iterations;
static unsigned long long overruns;
static unsigned long long dropped;

/*
 * The mailbox. Single producer (core 1), single consumer (core 0), power of two.
 *
 * A full ring drops the NEWEST and counts it. Blocking core 1 to make room would stall the
 * heartbeat, and a dropped keypress is a smaller failure than a stalled heartbeat -- the
 * heartbeat is what tells anyone holding the board that the machine is alive at all.
 */
#define RING 32
static vkvm_msg          ring[RING];
static volatile unsigned ring_head;     /* producer */
static volatile unsigned ring_tail;     /* consumer */

int vkvm_mailbox_post(const vkvm_msg *m) {
    unsigned head = __atomic_load_n(&ring_head, __ATOMIC_RELAXED);
    unsigned tail = __atomic_load_n(&ring_tail, __ATOMIC_ACQUIRE);
    unsigned next = (head + 1u) & (RING - 1u);

    if (m == NULL) {
        return -1;
    }
    if (next == (tail & (RING - 1u))) {
        dropped++;
        return -1;
    }
    ring[head & (RING - 1u)] = *m;
    __atomic_store_n(&ring_head, next, __ATOMIC_RELEASE);
    return 0;
}

/*
 * Where a key becomes a MIDP event, and the only place it may.
 *
 * Also where the log line lives. It used to be beside the debounce, which is now on core 1
 * -- and a printf there would both block a cooperative loop and, as this project found the
 * hard way on the panel, change the timing of the thing being measured.
 */
static void deliver_key(int key, int pressed) {
    vkvm_log_printf("[vkvm] key %s %s\n", vkvm_key_name(key), pressed ? "down" : "up");
    vkvm_send_key((javacall_key) key,
                  pressed ? JAVACALL_KEYPRESSED : JAVACALL_KEYRELEASED);
}

void vkvm_mailbox_drain(void) {
    unsigned tail = __atomic_load_n(&ring_tail, __ATOMIC_RELAXED);
    unsigned head = __atomic_load_n(&ring_head, __ATOMIC_ACQUIRE);

    while ((tail & (RING - 1u)) != (head & (RING - 1u))) {
        const vkvm_msg *m = &ring[tail & (RING - 1u)];

        switch (m->type) {
        case VKVM_MSG_KEY:
            deliver_key(m->a, m->b);
            break;
        case VKVM_MSG_MEDIA_END:
            /* The synth's end-of-clip is polled by vkvm_media_poll() today, which already
             * runs on this core. Left here because the message type is part of the frozen
             * contract and a reader should not have to wonder whether it is handled. */
            break;
        case VKVM_MSG_STALL:
            vkvm_log_printf("[vkvm] core1: the VM has not run for %d ms\n", m->a);
            break;
        default:
            break;
        }
        tail = (tail + 1u) & (RING - 1u);
    }
    __atomic_store_n(&ring_tail, tail, __ATOMIC_RELEASE);
}

/*
 * Emit a key from wherever the sampling happens to be running.
 *
 * The debounce code does not know which core it is on and should not have to: when core 1
 * is up it is running there and must go through the mailbox, and when it is not, it is on
 * the VM core already and can deliver directly.
 */
void vkvm_key_emit(int key, int pressed) {
    if (running) {
        vkvm_msg m;

        m.type = VKVM_MSG_KEY;
        m.a    = key;
        m.b    = pressed;
        (void) vkvm_mailbox_post(&m);
    } else {
        deliver_key(key, pressed);
    }
}

/* ------------------------------------------------------- the stall watchdog */

/*
 * Written by core 0, read by core 1. Relaxed atomics rather than a lock: an occasional
 * stale read delays the report by one period, and a lock here would let a diagnostic
 * deadlock the thing it is diagnosing.
 */
static volatile unsigned long  vm_marks;
static const char * volatile   vm_where = "before the VM started";

void vkvm_vm_mark(const char *where) {
    vm_where = where;
    vm_marks++;
}

void vkvm_vm_stall_watch(void *user) {
    static unsigned long       last_marks;
    static unsigned long long  last_change_us;
    static int                 said;
    unsigned long              now_marks = vm_marks;
    unsigned long long         t         = NOW_US();

    (void) user;
    if (now_marks != last_marks || last_change_us == 0) {
        last_marks     = now_marks;
        last_change_us = t;
        said           = 0;
        return;
    }
    /*
     * Three seconds. Long enough that a slow frame, a flash erase or a garbage collection
     * never trips it, short enough that whoever is watching the serial port has not yet
     * decided the board is dead and reached for the USB cable.
     */
    if (!said && t - last_change_us > 3000000ull) {
        said = 1;
        vkvm_log_printf("[vkvm] core1: THE VM HAS NOT RUN FOR %llu ms. Last seen in "
                        "\"%s\". Core 1 is fine -- %llu passes -- so this is core 0\n",
                        (t - last_change_us) / 1000ull, vm_where, iterations);
    }
}

int vkvm_core1_add(vkvm_core1_fn fn, void *user, unsigned period_us, const char *name) {
    if (fn == NULL || njobs >= VKVM_CORE1_MAX_JOBS) {
        vkvm_log_printf("[vkvm] core1: no room for \"%s\" (%d jobs max)\n",
                        (name != NULL) ? name : "?", VKVM_CORE1_MAX_JOBS);
        return -1;
    }
    jobs[njobs].fn        = fn;
    jobs[njobs].user      = user;
    jobs[njobs].period_us = (period_us == 0) ? 1 : period_us;
    jobs[njobs].name      = (name != NULL) ? name : "?";
    jobs[njobs].next_us   = 0;
    njobs++;
    return 0;
}

/* One pass over the job table. The whole of what core 1 does, and of what poll() does. */
static void run_due(void) {
    unsigned long long now = NOW_US();
    int i;

    iterations++;
    for (i = 0; i < njobs; i++) {
        if (now < jobs[i].next_us) {
            continue;
        }
        /*
         * Late by more than a whole period is an overrun, and it is counted rather than
         * left to be inferred from a symptom -- a second core that silently misses every
         * deadline looks exactly like one that is working.
         */
        if (jobs[i].next_us != 0 && now > jobs[i].next_us + jobs[i].period_us) {
            overruns++;
        }
        jobs[i].fn(jobs[i].user);
        jobs[i].next_us = now + jobs[i].period_us;
    }
}

int vkvm_core1_running(void) {
    return running;
}

/*
 * Withdraw core 1. See the header for why this exists at all.
 *
 * Order matters: the flag goes first, so that anything sampling it during the reset already
 * believes the jobs are its own responsibility rather than briefly believing nobody's.
 */
void vkvm_core1_stop(void) {
    if (!running) {
        return;
    }
    running = 0;
#if defined(ESP_PLATFORM)
    /* Nothing withdraws a FreeRTOS task safely from outside it, and nothing needs to: this
     * exists for the RP2350's flash hazard, which that chip does not have. The jobs would
     * then run on BOTH cores, so this deliberately does not pretend to work. */
    running = 1;
#elif defined(PICO_ON_DEVICE) || defined(PICO_SDK_VERSION_MAJOR)
    /* Resets core 1 AND clears its lockout registration, which is what makes the write path
     * in lfs_flash.c stop asking the SDK to park a core that is not there. */
    multicore_reset_core1();
#endif
}

void vkvm_core1_poll(void) {
    if (!running) {
        run_due();
    }
}

void vkvm_core1_stats(unsigned long long *out_iterations,
                      unsigned long long *out_overruns,
                      unsigned long long *out_dropped) {
    if (out_iterations != NULL) { *out_iterations = iterations; }
    if (out_overruns   != NULL) { *out_overruns   = overruns; }
    if (out_dropped    != NULL) { *out_dropped    = dropped; }
}

/* ------------------------------------------------------------ the second core */

#if defined(ESP_PLATFORM)

static void core1_task(void *arg) {
    (void) arg;
    for (;;) {
        run_due();
        /*
         * One tick. The shortest period registered today is the key scan at 5ms, and a
         * FreeRTOS tick is 10ms by default -- so this yields rather than spins, and the
         * periods above are honoured to within a tick. A job that needs finer than that
         * wants its own task, which is what the audio pump has.
         */
        vTaskDelay(1);
    }
}

int vkvm_core1_start(void) {
    TaskHandle_t h = NULL;

    if (njobs == 0) {
        return -1;
    }
    /*
     * PINNED. xTaskCreate leaves it to the scheduler, which may put it on the same core as
     * the VM -- and then "moved to core 1" is a comment rather than a fact. The audio pump
     * has the same bug today and is left alone here because changing two things at once is
     * how the last three days went.
     */
    if (xTaskCreatePinnedToCore(core1_task, "vkvm_core1", 3072, NULL, 5, &h, 1) != pdPASS) {
        vkvm_log_printf("[vkvm] core1: could not start the task; jobs run on the VM core\n");
        return -1;
    }
    running = 1;
    vkvm_log_printf("[vkvm] core1: %d job(s) on core 1\n", njobs);
    return 0;
}

/* FreeRTOS allocated the stack, so it owns the answer; uxTaskGetStackHighWaterMark is the
 * one to ask, and it needs the handle this function does not keep. -1 is the honest value
 * rather than a zero that reads as "nothing used". */
int vkvm_core1_stack_used(void) {
    return -1;
}

#elif defined(PICO_ON_DEVICE) || defined(PICO_SDK_VERSION_MAJOR)

/*
 * THE FLASH LOCKOUT IS THE PRICE OF ADMISSION, AND IT IS PAID IN TWO PLACES.
 *
 * The SDK says plainly (hardware/flash.h:111) that executing flash-resident code on the
 * second core WHILE A FLASH COMMAND IS IN PROGRESS is fatal -- not slow, fatal -- and this
 * target's RMS writes flash through littlefs. This function used to return -1 for that
 * reason, which was the right answer while nothing had been done about it.
 *
 * What was done: targets/rp2350/src/lfs_flash.c now writes through flash_safe_execute(),
 * and the call below registers this core as the one it parks. The two belong together, and
 * either one alone is worse than neither -- a lockout nobody enters does nothing, and a
 * running core 1 with no lockout is the crash described above.
 *
 * multicore_lockout_victim_init() is called ON CORE 1, from its entry point, because it
 * installs the FIFO handler that core 0 signals; calling it from core 0 would arm the wrong
 * core. flash_safe_execute() checks whether it happened and falls back to disabling
 * interrupts only, so the window between launch and that call is safe rather than racy.
 *
 * WHAT CORE 1'S STACK IS, AND WHY IT IS SAID OUT LOUD
 *
 * PICO_CORE1_STACK_SIZE, which defaults to PICO_STACK_SIZE -- and this target sets that to
 * 32KB because the C interpreter turns every Java call into a C call. Core 1 runs none of
 * that: the jobs are a heartbeat, a key scan and an audio refill. See the CMakeLists, where
 * it is set to 4KB; 32KB of SRAM is a tenth of what the VM's pool costs on a chip with 520.
 */
/*
 * CORE 1'S STACK, AND WHY IT IS NOT THE SDK'S.
 *
 * The SDK puts core 0's stack at the top of SCRATCH_Y and core 1's in SCRATCH_X, and says
 * why in its own linker script: "by default we put core 0 stack at the end of scratch Y, so
 * that if core 1 stack is not used then all of SCRATCH_X is free". That arrangement assumes
 * core 0's stack FITS IN SCRATCH_Y, which is 4KB.
 *
 * This target sets PICO_STACK_SIZE to 32KB, because the C interpreter turns every Java call
 * into a C call and 2KB is nowhere near enough. __StackBottom is then computed as
 * __StackTop - 32KB, and the result, read straight out of the linked image, was:
 *
 *     core 0   0x2007a000 .. 0x20082000      32KB, growing down from the top
 *     core 1   0x20080000 .. 0x20081000      4KB of SCRATCH_X
 *
 * Core 0's stack CONTAINS core 1's. The moment core 0 went more than 4KB deep -- which is
 * the first thing the interpreter does -- it wrote straight through core 1's stack.
 *
 * Nothing reported it. The section is NOLOAD so the linker placed a 32KB stack in a 4KB
 * region without complaint, and the arrangement had been correct for as long as core 1 was
 * unused, which was until this file started launching it.
 *
 * The symptom on hardware: core 1 ran 123,558 passes and stopped, at the moment the VM
 * started; every flash write then timed out waiting for a core that was no longer there,
 * and the first thing that noticed was MIDP failing to install a suite.
 *
 * So core 1 gets a stack of its own, in ordinary .bss, out of the scratch banks entirely.
 * 4KB against a measured worst case of 896 bytes for the audio path and 1,096 for the key
 * path -- measured by walking the call graph in the disassembly, since nothing here can
 * afford to find out the expensive way twice.
 */
#ifndef VKVM_CORE1_STACK_BYTES
#define VKVM_CORE1_STACK_BYTES 4096
#endif
static uint32_t vkvm_core1_stack[VKVM_CORE1_STACK_BYTES / sizeof(uint32_t)]
    __attribute__((aligned(8)));

/* Painted before launch so the high-water mark can be read back. A stack that died silently
 * once should be able to say how close it came the next time. */
#define STACK_PAINT 0xc1c1c1c1u

/*
 * The body of the self-test below. It does nothing, on purpose, and it lives in RAM because
 * flash_safe_execute() calls it with the flash inaccessible -- a function that did nothing
 * from flash would still fault on its own first instruction.
 */
static void __not_in_flash_func(lockout_selftest)(void *unused) {
    (void) unused;
}

static void core1_entry(void) {
    /*
     * FIRST, BEFORE ANY JOB RUNS. Until this returns, core 0 cannot park this core, and
     * core 0 is free to write flash at any moment -- the installer does it continuously
     * during boot, which is exactly when core 1 is being started.
     */
    multicore_lockout_victim_init();

    for (;;) {
        run_due();
        /*
         * No sleep. There is nothing else on this core to yield to, and the shortest period
         * registered is the audio refill -- which wants to be asked often enough that the
         * DMA never finds an unfilled buffer. run_due() is a clock read and a compare when
         * nothing is due.
         *
         * tight_loop_contents() is the SDK's hook for exactly this and expands to nothing
         * on hardware; it exists so the loop is not undefined behaviour to a compiler that
         * sees no side effects in it.
         */
        tight_loop_contents();
    }
}

int vkvm_core1_start(void) {
    int i;

    if (njobs == 0) {
        return -1;
    }

    /*
     * THE CHECK THAT WOULD HAVE SAVED TWO HARDWARE ROUND TRIPS.
     *
     * A stack inside the other core's stack is not a slow failure or an occasional one: it
     * is core 1 disappearing the moment core 0 goes deep, with no fault, no message, and a
     * consequence three subsystems away. The linker will not say so -- the section is
     * NOLOAD and it placed a 32KB stack in a 4KB region without a word -- so the invariant
     * is asserted here, where it can be stated in terms of what is actually wrong.
     *
     * __StackBottom and __StackTop are core 0's, from the linker script.
     */
    {
        extern char __StackBottom, __StackTop;
        uintptr_t   lo = (uintptr_t) vkvm_core1_stack;
        uintptr_t   hi = lo + sizeof(vkvm_core1_stack);

        if (hi > (uintptr_t) &__StackBottom && lo < (uintptr_t) &__StackTop) {
            vkvm_log_printf("[vkvm] core1: its stack (%08lx..%08lx) is inside core 0's "
                            "(%08lx..%08lx). Core 0 would overwrite it as soon as it went "
                            "deep. Not starting core 1\n",
                            (unsigned long) lo, (unsigned long) hi,
                            (unsigned long) (uintptr_t) &__StackBottom,
                            (unsigned long) (uintptr_t) &__StackTop);
            return -1;
        }
    }
    for (i = 0; i < (int) (sizeof(vkvm_core1_stack) / sizeof(vkvm_core1_stack[0])); i++) {
        vkvm_core1_stack[i] = STACK_PAINT;
    }

    multicore_launch_core1_with_stack(core1_entry, vkvm_core1_stack,
                                      sizeof(vkvm_core1_stack));

    /*
     * WAIT FOR THE LOCKOUT TO BE ARMED BEFORE RETURNING, which is not the same thing as
     * waiting for the core to start.
     *
     * multicore_launch_core1() returns as soon as core 1 has taken its entry point -- not
     * once it has run any of it. The caller's next move is to mount a filesystem and install
     * suites, which writes flash continuously, and flash_safe_execute() decides whether to
     * park core 1 by asking whether it has registered. A "no" during that window is answered
     * by disabling interrupts only, while core 1 is running from flash: the hazard this
     * whole arrangement exists to avoid, in the few microseconds nobody would think to look
     * at.
     *
     * The wait is microseconds in practice. The bound is there so that a core 1 that never
     * arrives leaves a message rather than a hang -- and the jobs then still run, from the
     * slice loop, because running stays 0.
     */
    for (i = 0; i < 1000 && !multicore_lockout_victim_is_initialized(1); i++) {
        busy_wait_us(100);
    }
    if (!multicore_lockout_victim_is_initialized(1)) {
        vkvm_log_printf("[vkvm] core1: started but never armed the flash lockout; "
                        "leaving the jobs on the VM core\n");
        multicore_reset_core1();
        return -1;
    }

    /*
     * PROVE THE LOCKOUT BEFORE ANYTHING DEPENDS ON IT.
     *
     * docs/AUDIO.md's acceptance list for W2 puts this first and says why: it is the
     * earliest mine in the whole feature and it can be stepped on without a VM. It was
     * skipped, and the bill arrived as "Error installing the suite: I/O error,
     * /vkvm/installer.tmp" -- a message about storage, three translations away from a
     * handshake between two cores, on a board that had just printed that everything was
     * fine.
     *
     * One no-op through flash_safe_execute() answers it. It touches no flash and costs
     * microseconds; what it exercises is the FIFO handshake, the mutex, and the victim
     * registration -- every part of the arrangement except the erase itself.
     *
     * AND IF IT FAILS, CORE 1 GOES AWAY. That is not a tidy-up, it is the only safe
     * answer: a core 1 that cannot be parked is a core 1 that will be executing from flash
     * during the next write, which the SDK calls fatal. Resetting it puts the board back
     * in the state it has always run in -- the jobs move to the slice loop, the heartbeat
     * follows the VM again, and the audio refills late instead of not at all. Worse, and
     * working, and it says so.
     */
    {
        int rc = flash_safe_execute(lockout_selftest, NULL, 1000);

        if (rc != PICO_OK) {
            vkvm_log_printf("[vkvm] core1: the flash lockout does not work (rc %d); "
                            "stopping core 1 and running the %d job(s) on the VM core. "
                            "-2 is a timeout, -4 is not permitted\n", rc, njobs);
            multicore_reset_core1();
            return -1;
        }
    }

    running = 1;
    vkvm_log_printf("[vkvm] core1: %d job(s) on core 1, %u byte stack at %08lx, "
                    "flash lockout ok\n",
                    njobs, (unsigned) sizeof(vkvm_core1_stack),
                    (unsigned long) (uintptr_t) vkvm_core1_stack);
    return 0;
}

int vkvm_core1_stack_used(void) {
    size_t n = sizeof(vkvm_core1_stack) / sizeof(vkvm_core1_stack[0]);
    size_t i;

    /* From the bottom up: the first word still carrying the paint is as deep as it went. */
    for (i = 0; i < n; i++) {
        if (vkvm_core1_stack[i] != STACK_PAINT) {
            break;
        }
    }
    return (int) ((n - i) * sizeof(vkvm_core1_stack[0]));
}

#else

int vkvm_core1_start(void) {
    /* One process. Not a failure: see vkvm_core1.h. */
    return -1;
}

int vkvm_core1_stack_used(void) {
    return -1;              /* there is no core 1 and therefore no stack of its own */
}

#endif
