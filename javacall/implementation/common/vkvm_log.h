/*
 * Where the log goes.
 *
 * Everything the VM and MIDP print -- System.out, MIDP's own REPORT lines, Java stack
 * traces, the VM's fatal errors -- arrives at javacall_print/javacall_print_chars. On a
 * desktop that is stdout and the job is done. On a device there is no stdout: the process
 * is inside RetroArch, which is inside a Vita, and anything written there is simply gone.
 *
 * That is not a cosmetic gap. A MIDlet that fails to start produces an exception and a
 * message, and without them the only observable fact is that it stopped -- which is what
 * "MIDlet exited, and nothing else" looks like from the outside. The difference between
 * "this jar uses a JSR that is stubbed" and "this jar is not preverified" is entirely in
 * text that was thrown away.
 *
 * So the port can also write to a file. Two rules it follows:
 *
 *   flush every line   The interesting log is the one written by a process that then
 *                      crashed or was powered off. Buffered output is exactly the output
 *                      that does not survive that, and this project has already lost
 *                      output to it twice on the other stack.
 *
 *   never fail loudly  If the log cannot be opened, everything still runs. A core that
 *                      refused to start because its log file was unwritable would be
 *                      worse than one that says nothing.
 */

#ifndef VKVM_LOG_H
#define VKVM_LOG_H

/**
 * Start writing the log to a file as well as to stdout.
 *
 * Truncates: the log of interest is the one from this run. A device log that grows across
 * every launch buries the run being debugged under the ones before it.
 *
 * @param path where to write, or NULL to stop writing to a file
 */
void vkvm_log_set_file(const char *path);

/**
 * Watch everything MIDP prints, line by line as it is printed.
 *
 * The one caller wants the suite ID out of the installer's own output; see logging.c.
 * Pass NULL to stop watching. The string is only valid for the duration of the call.
 */
typedef void (*vkvm_log_watch_fn)(const char *text);
void vkvm_log_set_watch(vkvm_log_watch_fn fn);

/** Non-zero if a log file is open. */
int vkvm_log_have_file(void);

/**
 * Write one line to the log, for the embedder's own messages.
 *
 * Goes to the same place as everything the VM prints, so the core's "installing" and
 * MIDP's exception end up interleaved in the order they happened -- which is the whole
 * value of having one log rather than two.
 */
void vkvm_log_printf(const char *fmt, ...);

#endif /* VKVM_LOG_H */
