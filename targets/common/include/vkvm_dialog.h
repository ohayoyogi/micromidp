/* Optional platform text-entry dialog. All functions run on the event thread. */
#ifndef VKVM_DIALOG_H
#define VKVM_DIALOG_H

#include <stdint.h>

typedef struct {
    /* Strings are borrowed for this call only; zero means accepted. */
    int (*request)(void *user, uint32_t id, int constraints, unsigned max_size,
                   const char *label, const char *text);
    void (*cancel)(void *user, uint32_t id);
    /* Optional dynamic availability check; NULL means always available. */
    int (*available)(void *user);
} vkvm_dialog_backend;

typedef int (*vkvm_dialog_sink)(void *user, uint32_t id, const char *text);
/* text == NULL denotes cancellation; the sink must copy non-NULL text. */
typedef struct {
    const vkvm_dialog_backend *backend;
    void *backend_user;
    vkvm_dialog_sink sink;
    void *sink_user;
    uint32_t serial, active;
} vkvm_dialog;

/* The process default starts with no backend, so other ports need no setup. */
vkvm_dialog *vkvm_dialog_default(void);
void vkvm_dialog_init(vkvm_dialog *dialog, const vkvm_dialog_backend *backend,
                      void *backend_user, vkvm_dialog_sink sink, void *sink_user);
int vkvm_dialog_available(const vkvm_dialog *dialog);
uint32_t vkvm_dialog_request(vkvm_dialog *dialog, int constraints, unsigned max_size,
                             const char *label, const char *text);
void vkvm_dialog_cancel(vkvm_dialog *dialog, uint32_t id);
/* A failed sink leaves the request active so delivery may be retried. */
int vkvm_dialog_complete(vkvm_dialog *dialog, uint32_t id, const char *text);
#endif
