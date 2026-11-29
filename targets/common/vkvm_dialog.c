#include "vkvm_dialog.h"
#include <string.h>

static vkvm_dialog default_dialog;
vkvm_dialog *vkvm_dialog_default(void) { return &default_dialog; }

void vkvm_dialog_init(vkvm_dialog *d, const vkvm_dialog_backend *backend,
                      void *backend_user, vkvm_dialog_sink sink, void *sink_user) {
    memset(d, 0, sizeof(*d));
    d->backend = backend;
    d->backend_user = backend_user;
    d->sink = sink;
    d->sink_user = sink_user;
}
int vkvm_dialog_available(const vkvm_dialog *d) {
    return d->backend && d->backend->request && d->sink &&
        (!d->backend->available || d->backend->available(d->backend_user));
}
uint32_t vkvm_dialog_request(vkvm_dialog *d, int constraints, unsigned max_size,
                             const char *label, const char *text) {
    uint32_t id;
    if (!vkvm_dialog_available(d) || d->active || !label || !text ||
        ((unsigned)constraints & 0x20000)) return 0;
    /* Zero is reserved for no request; never reuse an ID within a process. */
    if (d->serial == UINT32_MAX) return 0;
    id = ++d->serial;
    if (d->backend->request(d->backend_user, id, constraints, max_size, label, text))
        return 0;
    d->active = id;
    return id;
}
void vkvm_dialog_cancel(vkvm_dialog *d, uint32_t id) {
    if (!id || d->active != id) return;
    d->active = 0;
    if (d->backend && d->backend->cancel) d->backend->cancel(d->backend_user, id);
}
int vkvm_dialog_complete(vkvm_dialog *d, uint32_t id, const char *text) {
    if (!id || d->active != id || !d->sink) return -1;
    if (d->sink(d->sink_user, id, text)) return -1;
    d->active = 0;
    return 0;
}
