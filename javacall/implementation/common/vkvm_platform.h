/*
 * The two things a target with no operating system has to supply itself.
 *
 * Everywhere else in this port, "the platform" means a libc: the Vita, the desktop and the
 * ESP32-S3 all have a clock and a way to sleep, and the code just calls them. A bare
 * newlib -- the RP2350's -- has neither. Not because the chip cannot do either, but
 * because how you read a counter and how you idle are board decisions: one board's idle is
 * a WFI, another's is a scheduler yield, and a third has a watchdog that must be fed first.
 *
 * So on those targets the two are hooks, declared here and implemented by the application.
 * The rest of the port calls vkvm_sleep_ms() and does not know which it got.
 *
 * WHY SLEEPING MATTERS ENOUGH TO ABSTRACT
 *
 * A first attempt implemented the no-libc sleep as a spin on the clock. It works, and it
 * is wrong on a battery: the VM sleeps whenever it has nothing to run, which on an idle
 * MIDlet is most of the time, and a spin turns "nothing to do" into full power draw. The
 * hook exists so the board can idle properly.
 */

#ifndef VKVM_PLATFORM_H
#define VKVM_PLATFORM_H

#include <javacall_defs.h>

/**
 * Sleep for approximately this many milliseconds.
 *
 * On a hosted target this is nanosleep; on a bare one it is whatever the application
 * supplies through vkvm_platform_sleep_ms. Either may return early or late -- callers use
 * it for pacing, never for timing.
 */
void vkvm_sleep_ms(int ms);

/**
 * Run any timer whose deadline has passed.
 *
 * A no-op where the platform has threads, because there the timers run on one. Where it
 * does not, the loop that drives the VM has to call this -- the VM's own tick, the one
 * that makes thread switching and Thread.sleep work, is a timer.
 */
void vkvm_timers_poll(void);

/** Milliseconds until the earliest running timer is due (0 = due now), or -1 for none. */
javacall_int64 vkvm_timers_next_due(void);

#if defined(VKVM_NO_THREADS)

/**
 * Milliseconds since the board started. Supplied by the application.
 *
 * Also used by midp/time.c for every clock javacall asks for: a device with no calendar
 * answers "what time is it" with its uptime, which keeps differences meaningful even
 * though absolute values are meaningless.
 */
javacall_int64 vkvm_platform_now_ms(void);

/**
 * Idle for this many milliseconds. Supplied by the application.
 *
 * Expected to actually idle -- WFI, or the SDK's own sleep -- rather than spin.
 */
void vkvm_platform_sleep_ms(int ms);

#endif /* VKVM_NO_THREADS */

#endif /* VKVM_PLATFORM_H */
