#ifndef VKVM_DIALOG_QUEUE_H
#define VKVM_DIALOG_QUEUE_H
#include <stdint.h>
/* The JavaCall queue copies the event, and the VM wakes to deliver it. */
int vkvm_dialog_queue_sink(void *user, uint32_t id, const char *text);
#endif
