/*
 * The host policy: what END and the lid do.
 *
 * Kept out of the VM and out of the input sources on purpose. Whether the end key quits
 * the MIDlet, and whether closing the lid pauses it, are decisions of the phone's own UI;
 * this frontend only provides defaults for them and makes them configurable. The policy
 * is a pure state machine -- events in, actions out -- so it can be tested without a VM
 * and replaced without touching the code that carries the actions out.
 *
 * Defaults, all of them proposals rather than measured behaviour of a KYF31:
 *
 *   END pressed       request the MIDlet's exit; when it has exited, the frontend goes
 *                     back to the application manager (main.c, --on-exit)
 *   lid closed        release every key, ask the MIDlet to pause, blank the panel
 *   lid opened        unblank and redraw, release stale keys, ask the MIDlet to resume
 *   keys, lid closed  dropped (DOWN and REPEAT); a release is forwarded only for a key
 *                     whose press was
 */

#ifndef LDEV_POLICY_H
#define LDEV_POLICY_H

#include "ldev_keys.h"

typedef enum {
    LDEV_END_EXIT = 0,      /* request the MIDlet's exit */
    LDEV_END_IGNORE         /* do nothing; the key is consumed */
} ldev_end_action;

typedef enum {
    LDEV_LID_PAUSE = 0,     /* pause + blank */
    LDEV_LID_BLANK,         /* blank only; the MIDlet keeps running */
    LDEV_LID_NONE
} ldev_lid_action;

enum {
    LDEV_ACT_FORWARD     = 1 << 0,  /* pass the key to MIDP */
    LDEV_ACT_EXIT        = 1 << 1,
    LDEV_ACT_PAUSE       = 1 << 2,
    LDEV_ACT_RESUME      = 1 << 3,
    LDEV_ACT_BLANK       = 1 << 4,
    LDEV_ACT_UNBLANK     = 1 << 5,
    LDEV_ACT_RELEASE_ALL = 1 << 6,
    LDEV_ACT_REDRAW      = 1 << 7
};

typedef struct {
    ldev_end_action end_action;
    ldev_lid_action lid_action;
    ldev_lid        lid;
    int             paused_by_lid;
    int             exit_requested;
    unsigned char   forwarded[LDEV_KEY_COUNT];
} ldev_policy;

void ldev_policy_init(ldev_policy *p, ldev_end_action end, ldev_lid_action lid);

/** A logical key event, after the tracker. Returns LDEV_ACT_* flags. */
unsigned ldev_policy_key(ldev_policy *p, ldev_key key, ldev_key_state state);

/** A lid report. Repeated reports of the same state do nothing. */
unsigned ldev_policy_lid(ldev_policy *p, ldev_lid lid);

/** The VM session ended (or a new one started): forget the pending exit and held keys. */
void ldev_policy_session_reset(ldev_policy *p);

int ldev_policy_parse_end(const char *s, ldev_end_action *out);
int ldev_policy_parse_lid(const char *s, ldev_lid_action *out);

/** Space-separated names of the flags, for logs. */
const char *ldev_policy_actions_str(unsigned actions, char *buf, int buflen);

#endif /* LDEV_POLICY_H */
