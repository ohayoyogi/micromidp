/*
 * A progress screen for the things that happen before a MIDlet exists.
 *
 * Installing suites takes seconds per jar and used to show nothing at all, which on a
 * board with no serial cable attached is indistinguishable from a hang. See
 * targets/common/vkvm_splash.c.
 *
 *   vkvm_splash_begin();
 *   vkvm_splash_line(0, "Installing");
 *   vkvm_splash_line(1, "bench.jar");
 *   vkvm_splash_progress(1, 7);
 *   ...
 *   vkvm_splash_end();
 *
 * Safe to call on a board whose panel failed to start: everything becomes a no-op rather
 * than a failure, because not having a screen must not stop a board from booting.
 */

#ifndef VKVM_SPLASH_H
#define VKVM_SPLASH_H

#ifdef __cplusplus
extern "C" {
#endif

/** Take the panel and clear it. */
void vkvm_splash_begin(void);

/** Replace one line of text. Line 0 is the heading; 0..3 exist. */
void vkvm_splash_line(int line, const char *text);

/** Move the bar. Drawn even when the numbers are nonsense -- see the .c. */
void vkvm_splash_progress(int done, int total);

/** Give the panel back. */
void vkvm_splash_end(void);

#ifdef __cplusplus
}
#endif

#endif /* VKVM_SPLASH_H */
