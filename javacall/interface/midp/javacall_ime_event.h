/* microMIDP: copied text-dialog event for the JavaCall event queue. */
#ifndef JAVACALL_IME_EVENT_H
#define JAVACALL_IME_EVENT_H
#include <stddef.h>
#include <stdint.h>
#define JAVACALL_IME_EVENT_ID 0x494d
#define JAVACALL_IME_TEXT_MAX 8192
#define JAVACALL_IME_CANCELLED 0
#define JAVACALL_IME_DONE 1
/* microMIDP: transport availability notification shares the UI event route. */
#define JAVACALL_SOFTKEYS_CHANGED 2
typedef struct {
    int event_type, kind;
    uint32_t generation, text_length;
    char text[JAVACALL_IME_TEXT_MAX];
} javacall_ime_event;
#define JAVACALL_IME_HEADER_SIZE offsetof(javacall_ime_event, text)
#endif
