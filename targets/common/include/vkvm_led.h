/*
 * The board's single RGB LED, as a status display.
 *
 * On a board with no screen this is the whole user interface, and the reason it exists is
 * the rule this project keeps relearning: a still picture cannot tell "working" from
 * "hung". The stage says where the boot got to; the beat says it is still going.
 */

#ifndef VKVM_LED_H
#define VKVM_LED_H

typedef enum {
    VKVM_LED_BOOT,      /* blue    -- powered, before the filesystem                    */
    VKVM_LED_FS,        /* cyan    -- filesystem mounted                                */
    VKVM_LED_INSTALL,   /* yellow  -- installing a suite, breathing                     */
    VKVM_LED_RUNNING,   /* green   -- a MIDlet is running, breathing                    */
    VKVM_LED_DONE,      /* violet  -- the VM finished and nothing is wrong              */
    VKVM_LED_FAILED     /* red     -- stopped. The only colour that does not move.      */
} vkvm_led_stage_t;

void vkvm_led_init(void);

void vkvm_led_set_stage(vkvm_led_stage_t stage);

/** Advance the breathing. Call from whatever loop is driving the VM. */
void vkvm_led_beat(void);

#endif /* VKVM_LED_H */
