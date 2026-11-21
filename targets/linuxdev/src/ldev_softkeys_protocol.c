/* bananui system soft key protocol v1. */
#include "ldev_softkeys_protocol.h"
#include "ldev_dialog_protocol.h"
#include <string.h>

int ldev_softkeys_labels_line(char *out, size_t capacity, const char *labels[4]) {
    size_t pos = 0;
    int i;
    const char *prefix = "labels ";
    if (!out || !labels || capacity < 1) return -1;
    while (*prefix) {
        if (pos >= 4096 || pos + 1 >= capacity) return -1;
        out[pos++] = *prefix++;
    }
    for (i = 0; i < 4; ++i) {
        const unsigned char *p = (const unsigned char *)labels[i];
        if (!ldev_dialog_valid_utf8(labels[i])) return -1;
        while (*p) {
            unsigned char c = *p++;
            char esc = c == '\\' ? '\\' : c == '\t' ? 't' :
                       c == '\n' ? 'n' : c == '\r' ? 'r' : 0;
            /* The server rejects other unescaped ASCII control bytes. */
            if (!esc && (c < 32 || c == 127)) return -1;
            if (pos + (esc ? 2 : 1) > 4096 || pos + (esc ? 2 : 1) >= capacity)
                return -1;
            if (esc) { out[pos++] = '\\'; out[pos++] = esc; }
            else out[pos++] = (char)c;
        }
        if (i != 3) {
            if (pos >= 4096 || pos + 1 >= capacity) return -1;
            out[pos++] = '\t';
        }
    }
    /* The protocol limit excludes LF. */
    if (pos + 2 > capacity) return -1;
    out[pos++] = '\n';
    out[pos] = 0;
    return (int)pos;
}
