#include "vkvm_softkeys.h"
static const vkvm_softkeys_backend *current;
static void *current_user;
static int row_given;
void vkvm_softkeys_register(const vkvm_softkeys_backend *backend, void *user) {
    current = backend; current_user = user;
}
void vkvm_softkeys_give_row(int give) {
    row_given = give;
}
int vkvm_softkeys_enabled(void) {
    return current != 0 && row_given;
}
int vkvm_softkeys_available(void) {
    return current && current->available && current->available(current_user);
}
void vkvm_softkeys_labels(const char *left, const char *right) {
    if (current && current->labels) current->labels(current_user, left, right);
}
