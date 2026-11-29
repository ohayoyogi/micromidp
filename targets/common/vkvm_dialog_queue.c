#include "vkvm_dialog_queue.h"
#include <javacall_ime_event.h>
#include <javacall_events.h>
#include <javacall_lifecycle.h>
#include <string.h>

int vkvm_dialog_queue_sink(void *user, uint32_t id, const char *text) {
    javacall_ime_event event;
    size_t len = text ? strlen(text) : 0;
    (void)user;
    if (len > sizeof(event.text)) return -1;
    event.event_type = JAVACALL_IME_EVENT_ID;
    event.kind = text ? JAVACALL_IME_DONE : JAVACALL_IME_CANCELLED;
    event.generation = id;
    event.text_length = (uint32_t)len;
    if (len) memcpy(event.text, text, len);
    if (javacall_event_send((unsigned char *)&event,
                            (int)(JAVACALL_IME_HEADER_SIZE + len)) != JAVACALL_OK)
        return -1;
    javanotify_inform_event();
    javacall_schedule_vm_timeslice();
    return 0;
}
