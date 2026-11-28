/*
 * Line commands: the PC stand-in for the phone's keys and lid, and the control channel a
 * host UI or a test script uses.
 *
 *   cmd:-               read from stdin
 *   cmd:<path>          read a script file, or a FIFO (opened read-write, so the writer
 *                       closing it is not end of input)
 *
 * Commands, one per line, '#' starts a comment:
 *
 *   key <LOGICAL> down|up|repeat   one transition, through the same tracker and policy
 *                                  as a device key
 *   tap <LOGICAL> [ms]             down, then up after ms (default 80)
 *   lid open|closed|unknown        a lid report, as from SW_LID
 *   wait <ms>                      hold back the following lines of this source
 *   snap <file.ppm>                write what is on the display
 *   pause | resume                 ask the MIDlet to pause / resume
 *   input off | on                 stop / restart delivering keys; off releases every held
 *                                  key first, so nothing stays pressed in the MIDlet
 *   display off | on               stop / restart drawing, without touching the panel's
 *                                  power; on redraws the last frame
 *   redraw                         draw the last frame again
 *   freeze | thaw                  stop / restart the VM itself: no Java thread runs and
 *                                  the synthesiser is not advanced while frozen. Unlike
 *                                  pause, the MIDlet takes no part in it
 *   exit                           ask the MIDlet to exit (what END does by default)
 *   launch manager | launch suite <id>
 *                                  start that once nothing is running
 *   status                         print the session state
 *   echo <text>                    print the text, as a marker in the output
 *   quit                           stop the frontend (the VM is shut down first)
 *
 * Every command's outcome is reported on stdout as an "[ldev] ..." line.
 */

#ifndef LDEV_CMD_H
#define LDEV_CMD_H

#include "ldev_keys.h"

#include <stddef.h>

typedef enum {
    LDEV_CMD_NONE = 0,
    LDEV_CMD_KEY, LDEV_CMD_TAP, LDEV_CMD_LID, LDEV_CMD_WAIT, LDEV_CMD_SNAP,
    LDEV_CMD_PAUSE, LDEV_CMD_RESUME, LDEV_CMD_EXIT, LDEV_CMD_LAUNCH,
    LDEV_CMD_STATUS, LDEV_CMD_ECHO, LDEV_CMD_QUIT,
    LDEV_CMD_INPUT, LDEV_CMD_DISPLAY, LDEV_CMD_REDRAW,
    LDEV_CMD_FREEZE, LDEV_CMD_THAW, LDEV_CMD_IME
} ldev_cmd_type;

typedef struct {
    ldev_cmd_type  type;
    ldev_key       key;
    ldev_key_state state;
    ldev_lid       lid;
    int            ms;
    int            on;          /* input / display */
    char           arg[256];    /* snap path, echo text, launch target */
} ldev_cmd;

/**
 * @return 1 for a command, 0 for a blank or comment line, -1 with err set otherwise
 */
int ldev_cmd_parse(const char *line, ldev_cmd *out, char *err, size_t errlen);

typedef struct {
    int       fd;
    int       eof;
    char      label[128];
    char      buf[4096];
    size_t    used;
    long long wait_until;       /* monotonic ms; 0 = not waiting */
} ldev_cmd_source;

int  ldev_cmd_open(ldev_cmd_source *c, const char *args, char *err, size_t errlen);
void ldev_cmd_close(ldev_cmd_source *c);

/** Non-zero if the fd should be polled for reading (not at EOF, buffer not full). */
int  ldev_cmd_wants_read(const ldev_cmd_source *c);

/** Read what is available. Sets eof at end of input. */
void ldev_cmd_read(ldev_cmd_source *c);

/**
 * Run the complete lines that are due, calling fn for each command. Stops at a `wait`.
 *
 * @return the monotonic time the source next needs attention, or 0 if only new input
 *         can make it do anything
 */
long long ldev_cmd_run(ldev_cmd_source *c, long long now,
                       void (*fn)(const ldev_cmd *cmd, void *user), void *user);

/** Non-zero when the source is at EOF with nothing left to run. */
int  ldev_cmd_finished(const ldev_cmd_source *c);

#endif /* LDEV_CMD_H */
