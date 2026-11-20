/* bananui input dialog protocol v1, independent of the display backend. */
#include "ldev_dialog_protocol.h"

#include <stdio.h>
#include <string.h>

#define LINE_LIMIT 8192

int ldev_dialog_valid_utf8(const char *text) {
    const unsigned char *s = (const unsigned char *)text;
    if (!s) return 0;
    while (*s) {
        unsigned c = *s++, cp, minimum;
        int count, i;
        if (c < 0x80) continue;
        if (c >= 0xc2 && c <= 0xdf) { count = 1; cp = c & 0x1f; minimum = 0x80; }
        else if (c >= 0xe0 && c <= 0xef) { count = 2; cp = c & 0x0f; minimum = 0x800; }
        else if (c >= 0xf0 && c <= 0xf4) { count = 3; cp = c & 7; minimum = 0x10000; }
        else return 0;
        for (i = 0; i < count; ++i) {
            if ((*s & 0xc0) != 0x80) return 0;
            cp = (cp << 6) | (*s++ & 0x3f);
        }
        if (cp < minimum || cp > 0x10ffff || (cp >= 0xd800 && cp <= 0xdfff)) return 0;
    }
    return 1;
}

static int append(char *out, size_t capacity, size_t *pos, const char *s) {
    size_t n = strlen(s);
    if (*pos + n >= capacity || *pos + n > LINE_LIMIT) return -1;
    memcpy(out + *pos, s, n);
    *pos += n;
    out[*pos] = '\0';
    return 0;
}

static int escaped(char *out, size_t capacity, size_t *pos, const char *s) {
    while (*s) {
        char c[2] = { *s++, 0 };
        const char *part = c;
        if (c[0] == '\\') part = "\\\\";
        else if (c[0] == '\t') part = "\\t";
        else if (c[0] == '\n') part = "\\n";
        if (append(out, capacity, pos, part)) return -1;
    }
    return 0;
}

int ldev_dialog_edit_line(char *out, size_t capacity, uint32_t id,
                          int constraints, unsigned maxlen,
                          const char *title, const char *text) {
    static const char *const purposes[] = {"any", "email", "number", "phone", "url", "decimal"};
    static const struct { unsigned bit; const char *name; } hints[] = {
        { 0x10000, "password" }, { 0x40000, "sensitive" },
        { 0x80000, "no-predict" }, { 0x100000, "caps-word" },
        { 0x200000, "caps-sentence" }
    };
    unsigned base = (unsigned)constraints & 0xffff;
    size_t pos = 0, i;
    int first = 1, n;
    char prefix[96];
    if (!out || !capacity || !id || !ldev_dialog_valid_utf8(title) || !ldev_dialog_valid_utf8(text) || base >= 6 ||
        ((unsigned)constraints & 0x20000)) return -1;
    n = snprintf(prefix, sizeof(prefix), "edit %u %s ", (unsigned)id, purposes[base]);
    if (n < 0 || (size_t)n >= sizeof(prefix)) return -1;
    out[0] = '\0';
    if (append(out, capacity, &pos, prefix)) return -1;
    for (i = 0; i < sizeof(hints)/sizeof(hints[0]); ++i) {
        if ((unsigned)constraints & hints[i].bit) {
            if (!first && append(out, capacity, &pos, ",")) return -1;
            if (append(out, capacity, &pos, hints[i].name)) return -1;
            first = 0;
        }
    }
    if (first && append(out, capacity, &pos, "-")) return -1;
    n = snprintf(prefix, sizeof(prefix), " %u\t", maxlen);
    if (n < 0 || (size_t)n >= sizeof(prefix) || append(out, capacity, &pos, prefix) ||
        escaped(out, capacity, &pos, title) || append(out, capacity, &pos, "\t") ||
        escaped(out, capacity, &pos, text) || append(out, capacity, &pos, "\n")) return -1;
    return (int)pos;
}
