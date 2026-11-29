/* Optional system soft key bar. Strings are borrowed UTF-8 values. */
#ifndef VKVM_SOFTKEYS_H
#define VKVM_SOFTKEYS_H

typedef struct {
    int (*available)(void *user);
    void (*labels)(void *user, const char *left, const char *right);
} vkvm_softkeys_backend;
void vkvm_softkeys_register(const vkvm_softkeys_backend *backend, void *user);
int vkvm_softkeys_available(void);
void vkvm_softkeys_labels(const char *left, const char *right);
#endif
