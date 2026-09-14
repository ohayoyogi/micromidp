/*
 * The keys, as MIDP wants them.
 *
 * They go as the navigation codes -- JAVACALL_KEY_UP and friends, which are -1..-5 --
 * because that is what phoneME's key map converts. Read it and the reason is plain
 * (midp/src/highlevelui/keymap/default/native/keymap_input_md.c, keymap_get_game_action):
 *
 *     KEY_UP/DOWN/LEFT/RIGHT  ->  Canvas.UP/DOWN/LEFT/RIGHT
 *     KEY_SELECT              ->  Canvas.FIRE
 *     KEY_1/3/7/9             ->  Canvas.GAME_A/B/C/D
 *     everything else, digits 2/4/6/8/5 included  ->  0, no game action
 *
 * AN EARLIER VERSION SENT DIGITS, AND THAT WAS WRONG TWICE OVER
 *
 * The digit convention came from the other stack in this family, where the frontend sends
 * KeyConstants.VK_* and MIDPath's GenericEventMapper turns 2/4/6/8 into directions.
 * phoneME does not: those digits reach getGameAction() and come back 0.
 *
 * It looked like it worked because StarRaid checks the raw key codes as well as the game
 * action, so it moved while any MIDlet written the ordinary way would not have. What
 * finally showed it was the application manager, which is a List rather than a Canvas and
 * navigates on the codes above -- it simply ignored every key.
 *
 * The navigation codes satisfy both: the high-level UI moves, and a Canvas asking
 * getGameAction() gets the direction it expects.
 *
 * SHARED BY EVERY TARGET. Each machine used to carry its own copy of this file, and the
 * copies were identical apart from four lines of SDK call -- except that only one of them
 * logged key presses. docs/SETUP.md described the one that did, so it had been wrong about
 * the other for as long as both existed, and nothing could notice because there was
 * nothing to compare. The four lines are now behind vkvm_keys_hw.h.
 */

#include "vkvm_core1.h"
#include "vkvm_keys.h"
#include "vkvm_keys_hw.h"
#include "vkvm_pins.h"
#include "vkvm_input.h"
#include "vkvm_log.h"

#include "javacall_keypress.h"

/* Four consecutive samples agreeing before a transition is believed. At one poll per VM
 * slice this is a few milliseconds -- short enough not to eat a fast tap, long enough that
 * a mechanical switch's bounce cannot fake a second press. */
#define DEBOUNCE_SAMPLES 4

typedef struct {
    int           pin;
    javacall_key  key;
    int           pressed;      /* debounced state last delivered to MIDP */
    int           last_sample;  /* raw sample from the previous poll */
    unsigned char run;          /* consecutive samples agreeing with last_sample */
} vkvm_key_t;

static vkvm_key_t keys[] = {
    { VKVM_PIN_KEY_UP,    JAVACALL_KEY_UP, 0, 0, 0 },
    { VKVM_PIN_KEY_DOWN,  JAVACALL_KEY_DOWN, 0, 0, 0 },
    { VKVM_PIN_KEY_LEFT,  JAVACALL_KEY_LEFT, 0, 0, 0 },
    { VKVM_PIN_KEY_RIGHT, JAVACALL_KEY_RIGHT, 0, 0, 0 },
    { VKVM_PIN_KEY_FIRE,  JAVACALL_KEY_SELECT, 0, 0, 0 },
#ifdef VKVM_PIN_KEY_SOFT1
    { VKVM_PIN_KEY_SOFT1, JAVACALL_KEY_SOFT1, 0, 0, 0 },
#endif
#ifdef VKVM_PIN_KEY_SOFT2
    { VKVM_PIN_KEY_SOFT2, JAVACALL_KEY_SOFT2, 0, 0, 0 },
#endif
};

/*
 * THE APPLICATION MANAGER CANNOT BE OPERATED WITHOUT SOFT KEYS.
 *
 * This is the real check, and it is here rather than in CMakeLists.txt because here is
 * where the truth is. The build had a test that the BOARD declares soft keys, and it
 * passed while this table listed five entries and ignored them -- so it certified an image
 * whose select key opened a menu nobody could answer, which is not a better outcome than
 * no check at all.
 *
 * Why the manager needs them: AppManagerUIImpl is a Form and each entry carries seven
 * Command.ITEM commands -- Launch, Info, Remove, Update, Settings and more. Chameleon puts
 * that list behind the soft keys. The select key only invokes the entry's DEFAULT command,
 * which for an installed suite is openCmd (AppManagerUIImpl.java:843): it opens the suite
 * to show the MIDlets inside rather than launching anything. Everything past that first
 * step is on a soft key.
 */
#if defined(VKVM_BOOT_AMS) && \
    (!defined(VKVM_PIN_KEY_SOFT1) || !defined(VKVM_PIN_KEY_SOFT2))
#error "VKVM_BOOT_MODE=ams needs both soft keys: the manager's commands live on them"
#endif

#define NUM_KEYS (sizeof(keys) / sizeof(keys[0]))

/* Exposed so the delivery side can name the key in its log; see vkvm_core1.c. */
const char *vkvm_key_name(int k) {
    switch (k) {
    case JAVACALL_KEY_UP:     return "UP";
    case JAVACALL_KEY_DOWN:   return "DOWN";
    case JAVACALL_KEY_LEFT:   return "LEFT";
    case JAVACALL_KEY_RIGHT:  return "RIGHT";
    case JAVACALL_KEY_SELECT: return "FIRE";
    case JAVACALL_KEY_SOFT1:  return "SOFT1";
    case JAVACALL_KEY_SOFT2:  return "SOFT2";
    default:                  return "?";
    }
}

void vkvm_keys_init(void) {
    unsigned i;

    for (i = 0; i < NUM_KEYS; i++) {
        vkvm_key_gpio_init(keys[i].pin);
    }
}

void vkvm_keys_poll(void) {
    unsigned i;

    for (i = 0; i < NUM_KEYS; i++) {
        vkvm_key_t *k = &keys[i];
        /* Wired to ground; the pull-up reads high when the switch is open. */
        int sample = !vkvm_key_gpio_read(k->pin);

        if (sample == k->pressed) {
            k->run = 0;
        } else {
            k->run = (sample == k->last_sample) ? (unsigned char) (k->run + 1) : 1;
            if (k->run >= DEBOUNCE_SAMPLES) {
                k->pressed = sample;
                /*
                 * Emitted, not sent.
                 *
                 * This function now runs on core 1 where there is one, and core 1 may not
                 * call into MIDP -- see the top of vkvm_core1.h. vkvm_key_emit() posts to
                 * the mailbox there and delivers directly where there is no second core,
                 * so the debounce does not have to know which it is on.
                 *
                 * THE LOG LINE MOVED WITH IT, to the delivery side. It is worth keeping --
                 * "the key does nothing" otherwise has two explanations that look
                 * identical from the far side of a serial cable -- but a printf in a
                 * cooperative loop blocks the heartbeat, and this project has just spent
                 * three days on a bug where printing inside the thing being measured
                 * changed what was measured.
                 */
                vkvm_key_emit(k->key, sample);
                k->run = 0;
            }
        }
        k->last_sample = sample;
    }
}
