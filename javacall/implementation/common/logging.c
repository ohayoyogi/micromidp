/*
 * Logging.
 *
 * Everything the VM and MIDP print arrives here: System.out, Logging.report, the VM's own
 * fatal errors. On a desktop that is stdout; on a device it is whatever channel exists,
 * which is why this is one small file that a port replaces rather than something spread
 * through the tree. miniJVM needed exactly the same hook (vita_log_puts) for exactly the
 * same reason.
 *
 * Two things that have cost time on this project and are handled here:
 *
 *   the string is not nul-terminated   javacall_print_chars gets (pointer, length).
 *                                      Passing it to puts() prints whatever follows.
 *
 *   stdio is fully buffered off a tty  Both this stack and miniJVM lose everything they
 *                                      printed when the process is killed rather than
 *                                      exiting. That has produced "no output, must be
 *                                      hung" misdiagnoses on both. Flushing here costs
 *                                      nothing at these volumes and removes the trap for
 *                                      good -- stdbuf cannot be used against an armhf
 *                                      binary from an aarch64 host anyway.
 */

#include <javacall_logging.h>

#include "vkvm_log.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

/*
 * The log file, if one was asked for. See vkvm_log.h for why a device needs it at all.
 *
 * Kept open rather than reopened per line: MIDP prints a lot during startup, and an open
 * and close per line on a Vita's storage is slow enough to change what is being measured.
 */
static FILE *log_file;

/*
 * An optional watcher on everything MIDP prints.
 *
 * Added for one thing the core cannot learn any other way: the ID of a suite that has just
 * been installed. CommandLineInstaller prints it and nothing returns it -- there is no C
 * entry point that asks "what did you just install" -- so the only channel is the one the
 * installer already uses. Reading a program's output to find out what it did is not a nice
 * interface, but it is a stable one: that println has been in the file since Sun wrote it,
 * and the alternative is parsing MIDP's binary suite index.
 */
static vkvm_log_watch_fn log_watch;

void vkvm_log_set_watch(vkvm_log_watch_fn fn) {
    log_watch = fn;
}

void vkvm_log_set_file(const char *path) {
    if (log_file != NULL) {
        fclose(log_file);
        log_file = NULL;
    }
    if (path == NULL || *path == '\0') {
        return;
    }
    /* "w", not "a": the log of interest is this run's. Across launches an appended log
     * buries the run being debugged under the ones before it. */
    log_file = fopen(path, "w");
    /* No error if it fails. A core that refused to run because its log was unwritable
     * would be worse than one that says nothing. */
}

int vkvm_log_have_file(void) {
    return log_file != NULL;
}

void vkvm_log_printf(const char *fmt, ...) {
    char    buf[512];
    va_list ap;

    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);

    javacall_print(buf);
}

void javacall_print(const char *s) {
    if (log_watch != NULL && s != NULL) {
        log_watch(s);
    }
    if (s == NULL) {
        return;
    }
    fputs(s, stdout);
    fflush(stdout);
    if (log_file != NULL) {
        fputs(s, log_file);
        /* Flushed per line. The log worth having is the one written by a process that
         * then crashed or was switched off, and that is exactly the output buffering
         * loses. */
        fflush(log_file);
    }
}

void javacall_print_chars(const char *s, int length) {
    if (s == NULL || length <= 0) {
        return;
    }
    /*
     * The watcher has to see this form too.
     *
     * MIDP's System.out arrives here, not through javacall_print -- the two entry points
     * exist because one of them gets a length instead of a terminator (see the file
     * comment), and the caller picks by what it happens to have. Watching only the
     * terminated one watched the half that MIDlets do not use.
     */
    if (log_watch != NULL) {
        char line[256];
        int  n = (length < (int) sizeof(line) - 1) ? length : (int) sizeof(line) - 1;

        memcpy(line, s, (size_t) n);
        line[n] = 0;
        log_watch(line);
    }
    fwrite(s, 1, (size_t) length, stdout);
    fflush(stdout);
    if (log_file != NULL) {
        fwrite(s, 1, (size_t) length, log_file);
        fflush(log_file);
    }
}

/*
 * The printf length modifier for javacall_int64. Reported rather than hard-coded because
 * it differs between toolchains, and getting it wrong corrupts every log line that
 * carries a 64-bit value instead of just the number in it.
 */
const char *javacall_jlong_format_specifier(void) {
    return "%lld";
}

const char *javacall_julong_format_specifier(void) {
    return "%llu";
}
