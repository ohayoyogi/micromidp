/* Unit test: the dialog sink copies the result into the JavaCall event queue. */
#include "vkvm_dialog_queue.h"
#include <javacall_ime_event.h>
#include <javacall_events.h>
#include <javacall_lifecycle.h>
/* Decode real MIDP events without requiring a generated VM configuration. */
#define _JVM_CONFIG_H_
#include <midp_ime_event_decode.h>
#include <stdio.h>
#include <string.h>

static javacall_ime_event received;
static int length, fail, wakes, schedules;
static char decoded_text[JAVACALL_IME_TEXT_MAX + 1];
pcsl_string_status pcsl_string_convert_from_utf8(const jbyte *buffer, jsize size, pcsl_string *out) {
    (void)out;
    memcpy(decoded_text, buffer, (size_t)size);
    decoded_text[size] = 0;
    return PCSL_STRING_OK;
}
javacall_result javacall_event_send(unsigned char *buffer, int size) {
    if (fail) return JAVACALL_FAIL;
    if ((size_t)size > sizeof(received)) return JAVACALL_FAIL;
    length = size;
    memcpy(&received, buffer, (size_t)size);
    return JAVACALL_OK;
}
void javanotify_inform_event(void) { ++wakes; }
void javacall_schedule_vm_timeslice(void) { ++schedules; }
int main(void) {
    char text[] = "\xe3\x81\x82";
    char large[JAVACALL_IME_TEXT_MAX + 2];
    MidpEvent decoded;
    memset(&decoded, 0, sizeof(decoded));
    if (vkvm_dialog_queue_sink(NULL, 0x80000001u, text) ||
        received.event_type != JAVACALL_IME_EVENT_ID || received.kind != JAVACALL_IME_DONE ||
        received.generation != 0x80000001u || received.text_length != 3 ||
        length != (int)JAVACALL_IME_HEADER_SIZE + 3 || memcmp(received.text, text, 3) ||
        wakes != 1 || schedules != 1) return 1;
    if (!midp_decode_ime_event((const unsigned char *)&received, length, &decoded) ||
        decoded.type != MIDP_EXTERNAL_IME_EVENT || decoded.intParam1 != JAVACALL_IME_DONE ||
        (uint32_t)decoded.intParam2 != 0x80000001u || memcmp(decoded_text, text, 3) ||
        midp_decode_ime_event((const unsigned char *)&received, length - 1, &decoded)) return 1;
    text[0] = 'x';
    if ((unsigned char)received.text[0] != 0xe3) return 1;
    received.text[0] = 0;
    if (midp_decode_ime_event((const unsigned char *)&received, length, &decoded)) return 1;
    if (vkvm_dialog_queue_sink(NULL, 7, NULL) || received.kind != JAVACALL_IME_CANCELLED ||
        received.generation != 7 || received.text_length != 0 ||
        length != (int)JAVACALL_IME_HEADER_SIZE ||
        !midp_decode_ime_event((const unsigned char *)&received, length, &decoded) ||
        decoded.intParam1 != JAVACALL_IME_CANCELLED) return 1;
    received.kind = JAVACALL_SOFTKEYS_CHANGED;
    if (!midp_decode_ime_event((const unsigned char *)&received, length, &decoded) ||
        decoded.intParam1 != JAVACALL_SOFTKEYS_CHANGED) return 1;
    received.text_length = 1;
    if (midp_decode_ime_event((const unsigned char *)&received, length + 1, &decoded)) return 1;
    memset(large, 'a', sizeof(large));
    large[JAVACALL_IME_TEXT_MAX] = 0;
    if (vkvm_dialog_queue_sink(NULL, 8, large) || received.text_length != JAVACALL_IME_TEXT_MAX)
        return 1;
    large[JAVACALL_IME_TEXT_MAX] = 'a';
    large[JAVACALL_IME_TEXT_MAX + 1] = 0;
    if (vkvm_dialog_queue_sink(NULL, 8, large) == 0) return 1;
    fail = 1;
    if (vkvm_dialog_queue_sink(NULL, 9, "x") == 0 || wakes != 3 || schedules != 3) return 1;
    puts("dialog queue: passed");
    return 0;
}
