#ifndef STORAGE_HOST_PICO_STDIO_H
#define STORAGE_HOST_PICO_STDIO_H
#include <stddef.h>
#include <stdbool.h>
void stdio_put_string(const char *buffer, size_t length, bool crlf, bool show_user);
#endif
