#include "ldev_policy.h"

#include <stdio.h>
#include <string.h>

void ldev_policy_init(ldev_policy *p, ldev_end_action end, ldev_lid_action lid) {
    memset(p, 0, sizeof(*p));
    p->end_action = end;
    p->lid_action = lid;
    p->lid = LDEV_LID_UNKNOWN;
}

void ldev_policy_session_reset(ldev_policy *p) {
    p->exit_requested = 0;
    memset(p->forwarded, 0, sizeof(p->forwarded));
}

unsigned ldev_policy_key(ldev_policy *p, ldev_key key, ldev_key_state state) {
    if (key <= LDEV_KEY_NONE || key >= LDEV_KEY_COUNT) {
        return 0;
    }

    /* END is the host's key in every lid state; it never reaches MIDP. */
    if (key == LDEV_KEY_END) {
        if (state == LDEV_DOWN && p->end_action == LDEV_END_EXIT && !p->exit_requested) {
            p->exit_requested = 1;
            return LDEV_ACT_EXIT;
        }
        return 0;
    }

    if (state == LDEV_UP) {
        if (p->forwarded[key]) {
            p->forwarded[key] = 0;
            return LDEV_ACT_FORWARD;
        }
        return 0;
    }

    if (p->lid == LDEV_LID_CLOSED && p->lid_action != LDEV_LID_NONE) {
        return 0;
    }
    if (state == LDEV_DOWN) {
        p->forwarded[key] = 1;
        return LDEV_ACT_FORWARD;
    }
    /* REPEAT: only for a key whose press MIDP saw. */
    return p->forwarded[key] ? LDEV_ACT_FORWARD : 0;
}

unsigned ldev_policy_lid(ldev_policy *p, ldev_lid lid) {
    unsigned act = 0;
    ldev_lid was = p->lid;

    if (lid == was) {
        return 0;
    }
    p->lid = lid;

    if (lid == LDEV_LID_CLOSED) {
        if (p->lid_action == LDEV_LID_NONE) {
            return 0;
        }
        act |= LDEV_ACT_RELEASE_ALL | LDEV_ACT_BLANK;
        if (p->lid_action == LDEV_LID_PAUSE) {
            act |= LDEV_ACT_PAUSE;
            p->paused_by_lid = 1;
        }
        return act;
    }

    /*
     * OPEN, or UNKNOWN after CLOSED (a source that lost track). Both mean the user may
     * be looking at the screen, so undo what closing did. UNKNOWN at start-up, before any
     * report, is treated as open and needs no action.
     */
    if (was == LDEV_LID_CLOSED && p->lid_action != LDEV_LID_NONE) {
        act |= LDEV_ACT_UNBLANK | LDEV_ACT_REDRAW | LDEV_ACT_RELEASE_ALL;
        if (p->paused_by_lid) {
            act |= LDEV_ACT_RESUME;
            p->paused_by_lid = 0;
        }
    }
    return act;
}

int ldev_policy_parse_end(const char *s, ldev_end_action *out) {
    if (strcmp(s, "exit") == 0) {
        *out = LDEV_END_EXIT;
    } else if (strcmp(s, "ignore") == 0) {
        *out = LDEV_END_IGNORE;
    } else {
        return -1;
    }
    return 0;
}

int ldev_policy_parse_lid(const char *s, ldev_lid_action *out) {
    if (strcmp(s, "pause") == 0) {
        *out = LDEV_LID_PAUSE;
    } else if (strcmp(s, "blank") == 0) {
        *out = LDEV_LID_BLANK;
    } else if (strcmp(s, "none") == 0) {
        *out = LDEV_LID_NONE;
    } else {
        return -1;
    }
    return 0;
}

const char *ldev_policy_actions_str(unsigned a, char *buf, int buflen) {
    static const char *const names[] = {
        "forward", "exit", "pause", "resume", "blank", "unblank", "release-all", "redraw"
    };
    int i, n = 0;

    buf[0] = '\0';
    for (i = 0; i < 8; i++) {
        if (a & (1u << i)) {
            n += snprintf(buf + n, (size_t) (buflen > n ? buflen - n : 0), "%s%s",
                          n ? " " : "", names[i]);
        }
    }
    if (n == 0) {
        snprintf(buf, (size_t) buflen, "none");
    }
    return buf;
}
