/* bananui input dialog protocol v1, independent of the display backend. */
#ifndef LDEV_DIALOG_PROTOCOL_H
#define LDEV_DIALOG_PROTOCOL_H

#include <stddef.h>
#include <stdint.h>

/* Reject malformed UTF-8, including surrogate code points and overlong forms. */
int ldev_dialog_valid_utf8(const char *text);
/* Return the line length, or -1 if invalid or too large for protocol or buffer. */
int ldev_dialog_edit_line(char *out, size_t capacity, uint32_t id,
                          int constraints, unsigned maxlen,
                          const char *title, const char *text);

#endif
