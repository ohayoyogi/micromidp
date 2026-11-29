/* microMIDP: decode a copied dialog event on the VM event thread. */
#ifndef MIDP_IME_EVENT_DECODE_H
#define MIDP_IME_EVENT_DECODE_H
#include <javacall_ime_event.h>
#include <midpEvents.h>
#include <string.h>

static int midp_decode_ime_event(const unsigned char *buffer, int length,
                                 MidpEvent *out) {
    struct dialog_header {
        int event_type, kind;
        uint32_t generation, text_length;
    } header;
    const unsigned char *text;
    typedef char header_size_check[sizeof(header) == JAVACALL_IME_HEADER_SIZE ? 1 : -1];
    (void)sizeof(header_size_check);
    if (length < (int)JAVACALL_IME_HEADER_SIZE) return 0;
    memcpy(&header, buffer, sizeof(header));
    text = buffer + JAVACALL_IME_HEADER_SIZE;
    if (header.event_type != JAVACALL_IME_EVENT_ID ||
        header.text_length > JAVACALL_IME_TEXT_MAX ||
        (size_t)length != JAVACALL_IME_HEADER_SIZE + header.text_length ||
        (header.kind != JAVACALL_IME_CANCELLED && header.kind != JAVACALL_IME_DONE &&
         header.kind != JAVACALL_SOFTKEYS_CHANGED)) return 0;
    if (header.kind == JAVACALL_IME_DONE) {
        if (memchr(text, 0, header.text_length) ||
            pcsl_string_convert_from_utf8((const jbyte *)text, (jsize)header.text_length,
                                          &out->stringParam1) != PCSL_STRING_OK) return 0;
    } else if (header.text_length) return 0;
    out->type = MIDP_EXTERNAL_IME_EVENT;
    out->intParam1 = header.kind;
    /* Preserve the unsigned request ID's bits through a Java int. */
    memcpy(&out->intParam2, &header.generation, sizeof(header.generation));
    return 1;
}
#endif
