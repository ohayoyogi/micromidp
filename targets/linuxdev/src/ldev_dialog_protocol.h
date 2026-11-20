/* bananui input dialog protocol v1, independent of the display backend. */
#ifndef LDEV_DIALOG_PROTOCOL_H
#define LDEV_DIALOG_PROTOCOL_H

#include <stddef.h>
#include <stdint.h>

/* title and text must be valid, NUL-terminated UTF-8. Return the line length,
 * or -1 if the request is invalid or does not fit the protocol or buffer. */
int ldev_dialog_edit_line(char *out, size_t capacity, uint32_t id,
                          int constraints, unsigned maxlen,
                          const char *title, const char *text);

#endif
