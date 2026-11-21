/* bananui system soft key protocol v1. */
#ifndef LDEV_SOFTKEYS_PROTOCOL_H
#define LDEV_SOFTKEYS_PROTOCOL_H

#include <stddef.h>

/* Returns bytes including LF, or -1 for invalid UTF-8 or an oversized line. */
int ldev_softkeys_labels_line(char *out, size_t capacity, const char *labels[4]);

#endif
