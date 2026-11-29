#include "ldev_cmd.h"
#include "ldev_log.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int parse_ms(const char *s, int *out) {
    char *end;
    long v = strtol(s, &end, 10);

    if (end == s || *end != '\0' || v < 0 || v > 3600000) {
        return -1;
    }
    *out = (int) v;
    return 0;
}

/* The rest of the line after the first word, trimmed. */
static void rest_of_line(const char *line, char *out, size_t outlen) {
    const char *p = line;
    size_t n;

    while (*p == ' ' || *p == '\t') {
        p++;
    }
    while (*p != '\0' && *p != ' ' && *p != '\t') {
        p++;
    }
    while (*p == ' ' || *p == '\t') {
        p++;
    }
    snprintf(out, outlen, "%s", p);
    n = strlen(out);
    while (n > 0 && (out[n - 1] == '\n' || out[n - 1] == '\r' ||
                     out[n - 1] == ' ' || out[n - 1] == '\t')) {
        out[--n] = '\0';
    }
}

int ldev_cmd_parse(const char *line, ldev_cmd *out, char *err, size_t errlen) {
    char buf[320];
    char *tok[4];
    int ntok = 0;
    char *p;

    memset(out, 0, sizeof(*out));
    snprintf(buf, sizeof(buf), "%s", line);
    for (p = strtok(buf, " \t\r\n"); p != NULL && ntok < 4; p = strtok(NULL, " \t\r\n")) {
        tok[ntok++] = p;
    }
    if (ntok == 0 || tok[0][0] == '#') {
        return 0;
    }

    if (strcmp(tok[0], "ime") == 0) {
        out->type = LDEV_CMD_IME;
        rest_of_line(line, out->arg, sizeof(out->arg));
        return 1;
    }
    if (strcmp(tok[0], "echo") == 0) {
        out->type = LDEV_CMD_ECHO;
        rest_of_line(line, out->arg, sizeof(out->arg));
        return 1;
    }
    /* Comments end every other command. */
    {
        int i;
        for (i = 1; i < ntok; i++) {
            if (tok[i][0] == '#') {
                ntok = i;
                break;
            }
        }
    }

    if (strcmp(tok[0], "key") == 0 || strcmp(tok[0], "tap") == 0) {
        int is_tap = tok[0][0] == 't';

        if (ntok < 2 || ntok > 3) {
            snprintf(err, errlen, is_tap ? "expected: tap <KEY> [ms]"
                                         : "expected: key <KEY> down|up|repeat");
            return -1;
        }
        out->key = ldev_key_parse(tok[1]);
        if (out->key == LDEV_KEY_NONE) {
            snprintf(err, errlen, "unknown key '%s'", tok[1]);
            return -1;
        }
        if (is_tap) {
            out->type = LDEV_CMD_TAP;
            out->ms = 80;
            if (ntok == 3 && parse_ms(tok[2], &out->ms) != 0) {
                snprintf(err, errlen, "bad duration '%s'", tok[2]);
                return -1;
            }
            return 1;
        }
        out->type = LDEV_CMD_KEY;
        if (ntok != 3) {
            snprintf(err, errlen, "expected: key <KEY> down|up|repeat");
            return -1;
        }
        if (strcmp(tok[2], "down") == 0) {
            out->state = LDEV_DOWN;
        } else if (strcmp(tok[2], "up") == 0) {
            out->state = LDEV_UP;
        } else if (strcmp(tok[2], "repeat") == 0) {
            out->state = LDEV_REPEAT;
        } else {
            snprintf(err, errlen, "expected down, up or repeat, got '%s'", tok[2]);
            return -1;
        }
        return 1;
    }

    if (strcmp(tok[0], "lid") == 0) {
        out->type = LDEV_CMD_LID;
        if (ntok != 2) {
            snprintf(err, errlen, "expected: lid open|closed|unknown");
            return -1;
        }
        if (strcmp(tok[1], "open") == 0) {
            out->lid = LDEV_LID_OPEN;
        } else if (strcmp(tok[1], "closed") == 0) {
            out->lid = LDEV_LID_CLOSED;
        } else if (strcmp(tok[1], "unknown") == 0) {
            out->lid = LDEV_LID_UNKNOWN;
        } else {
            snprintf(err, errlen, "expected open, closed or unknown, got '%s'", tok[1]);
            return -1;
        }
        return 1;
    }

    if (strcmp(tok[0], "wait") == 0) {
        out->type = LDEV_CMD_WAIT;
        if (ntok != 2 || parse_ms(tok[1], &out->ms) != 0) {
            snprintf(err, errlen, "expected: wait <ms>");
            return -1;
        }
        return 1;
    }

    if (strcmp(tok[0], "snap") == 0) {
        out->type = LDEV_CMD_SNAP;
        if (ntok != 2) {
            snprintf(err, errlen, "expected: snap <file.ppm>");
            return -1;
        }
        snprintf(out->arg, sizeof(out->arg), "%s", tok[1]);
        return 1;
    }

    if (strcmp(tok[0], "input") == 0 || strcmp(tok[0], "display") == 0) {
        out->type = tok[0][0] == 'i' ? LDEV_CMD_INPUT : LDEV_CMD_DISPLAY;
        if (ntok == 2 && strcmp(tok[1], "on") == 0) {
            out->on = 1;
            return 1;
        }
        if (ntok == 2 && strcmp(tok[1], "off") == 0) {
            out->on = 0;
            return 1;
        }
        snprintf(err, errlen, "expected: %s on|off", tok[0]);
        return -1;
    }

    if (strcmp(tok[0], "launch") == 0) {
        out->type = LDEV_CMD_LAUNCH;
        if (ntok == 2 && strcmp(tok[1], "manager") == 0) {
            snprintf(out->arg, sizeof(out->arg), "manager");
            return 1;
        }
        if (ntok == 3 && strcmp(tok[1], "suite") == 0) {
            snprintf(out->arg, sizeof(out->arg), "%s", tok[2]);
            return 1;
        }
        snprintf(err, errlen, "expected: launch manager | launch suite <id>");
        return -1;
    }

    if (ntok == 1) {
        static const struct { const char *name; ldev_cmd_type type; } simple[] = {
            { "pause",  LDEV_CMD_PAUSE },  { "resume", LDEV_CMD_RESUME },
            { "exit",   LDEV_CMD_EXIT },   { "status", LDEV_CMD_STATUS },
            { "quit",   LDEV_CMD_QUIT },   { "redraw", LDEV_CMD_REDRAW },
            { "freeze", LDEV_CMD_FREEZE }, { "thaw",   LDEV_CMD_THAW }
        };
        size_t i;

        for (i = 0; i < sizeof(simple) / sizeof(simple[0]); i++) {
            if (strcmp(tok[0], simple[i].name) == 0) {
                out->type = simple[i].type;
                return 1;
            }
        }
    }

    snprintf(err, errlen, "unknown command '%s'", tok[0]);
    return -1;
}

int ldev_cmd_open(ldev_cmd_source *c, const char *args, char *err, size_t errlen) {
    struct stat st;

    memset(c, 0, sizeof(*c));
    if (args[0] == '\0' || strcmp(args, "-") == 0) {
        c->fd = dup(0);
        snprintf(c->label, sizeof(c->label), "stdin");
    } else {
        /*
         * A FIFO is opened read-write: with only a reader, every writer closing it would be
         * end of input, and a test that sends commands one `echo` at a time would stop the
         * frontend after the first.
         */
        int flags = O_RDONLY;
        if (stat(args, &st) == 0 && S_ISFIFO(st.st_mode)) {
            flags = O_RDWR;
        }
        c->fd = open(args, flags | O_CLOEXEC);
        snprintf(c->label, sizeof(c->label), "%s", args);
    }
    if (c->fd < 0) {
        snprintf(err, errlen, "cmd: %s: %s", args[0] ? args : "stdin", strerror(errno));
        return -1;
    }
    fcntl(c->fd, F_SETFL, fcntl(c->fd, F_GETFL) | O_NONBLOCK);
    return 0;
}

void ldev_cmd_close(ldev_cmd_source *c) {
    if (c->fd >= 0) {
        close(c->fd);
    }
    c->fd = -1;
    c->eof = 1;
}

int ldev_cmd_wants_read(const ldev_cmd_source *c) {
    return c->fd >= 0 && !c->eof && c->used < sizeof(c->buf) - 1;
}

void ldev_cmd_read(ldev_cmd_source *c) {
    while (ldev_cmd_wants_read(c)) {
        ssize_t n = read(c->fd, c->buf + c->used, sizeof(c->buf) - 1 - c->used);

        if (n > 0) {
            c->used += (size_t) n;
            continue;
        }
        if (n == 0) {
            c->eof = 1;
        } else if (errno == EINTR) {
            continue;
        } else if (errno != EAGAIN && errno != EWOULDBLOCK) {
            ldev_log("cmd: %s: %s\n", c->label, strerror(errno));
            c->eof = 1;
        }
        break;
    }
}

long long ldev_cmd_run(ldev_cmd_source *c, long long now,
                       void (*fn)(const ldev_cmd *cmd, void *user), void *user) {
    for (;;) {
        char line[512];
        char *nl;
        size_t len;
        ldev_cmd cmd;
        char err[160];
        int r;

        if (c->wait_until != 0) {
            if (now < c->wait_until) {
                return c->wait_until;
            }
            c->wait_until = 0;
        }

        nl = memchr(c->buf, '\n', c->used);
        if (nl == NULL) {
            if (c->eof && c->used > 0) {
                nl = c->buf + c->used;      /* last line without a newline */
            } else if (c->used >= sizeof(c->buf) - 1) {
                ldev_log("cmd: %s: line too long; discarded\n", c->label);
                c->used = 0;
                return 0;
            } else {
                return 0;
            }
        }
        len = (size_t) (nl - c->buf);
        if (len >= sizeof(line)) {
            len = sizeof(line) - 1;
        }
        memcpy(line, c->buf, len);
        line[len] = '\0';
        if (nl < c->buf + c->used) {
            nl++;
        }
        c->used -= (size_t) (nl - c->buf);
        memmove(c->buf, nl, c->used);

        r = ldev_cmd_parse(line, &cmd, err, sizeof(err));
        if (r < 0) {
            ldev_notify("error %s: %s", err, line);
            continue;
        }
        if (r == 0) {
            continue;
        }
        if (cmd.type == LDEV_CMD_WAIT) {
            c->wait_until = now + cmd.ms;
            continue;
        }
        fn(&cmd, user);
    }
}

int ldev_cmd_finished(const ldev_cmd_source *c) {
    return c->eof && c->used == 0 && c->wait_until == 0;
}
