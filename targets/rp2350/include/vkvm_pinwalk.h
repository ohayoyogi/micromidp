#ifndef VKVM_PINWALK_H
#define VKVM_PINWALK_H

/* Built only with -DVKVM_PIN_WALK=1. Never returns: it is a bench instrument, not a mode
 * the firmware passes through. */
void vkvm_pinwalk(void);

#endif
