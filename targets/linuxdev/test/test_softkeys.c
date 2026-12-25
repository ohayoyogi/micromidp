/* Exercise reconnect, replacement, pause and event notification without a VM. */
#include "ldev_softkeys.h"
#include <javacall_events.h>
#include <javacall_ime_event.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int events;
javacall_result javacall_event_send(unsigned char *buffer, int length) {
    javacall_ime_event *e = (javacall_ime_event *)buffer;
    if (length != (int)JAVACALL_IME_HEADER_SIZE || e->kind != JAVACALL_SOFTKEYS_CHANGED) abort();
    ++events; return JAVACALL_OK;
}
void javanotify_inform_event(void) { }
void javacall_schedule_vm_timeslice(void) { }
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); exit(1); } } while (0)
static void drive(ldev_softkeys *c, long long now) {
    struct pollfd p;
    if (ldev_softkeys_prepare(c, &p, now)) {
        CHECK(poll(&p, 1, 20) >= 0);
        ldev_softkeys_dispatch(c, p.revents, now);
    }
}
static int listen_at(const char *path) {
    struct sockaddr_un addr;
    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    CHECK(fd >= 0); memset(&addr, 0, sizeof(addr)); addr.sun_family = AF_UNIX;
    snprintf(addr.sun_path, sizeof(addr.sun_path), "%s", path);
    CHECK(bind(fd, (struct sockaddr *)&addr, sizeof(addr)) == 0);
    CHECK(listen(fd, 1) == 0); return fd;
}
int main(void) {
    char dir[] = "/tmp/mmsoftkey-XXXXXX", path[108], data[512];
    int server, peer, n;
    ldev_softkeys c;
    CHECK(!vkvm_softkeys_available());
    vkvm_softkeys_labels("ignored", "ignored");
    CHECK(mkdtemp(dir) != NULL); CHECK(setenv("XDG_RUNTIME_DIR", dir, 1) == 0);
    snprintf(path, sizeof(path), "%s/bananui-softkeys", dir);
    ldev_softkeys_init(&c, "example.app");
    vkvm_softkeys_register(&ldev_softkeys_backend, &c);
    CHECK(!vkvm_softkeys_enabled());           /* auto keeps the in-window row */
    vkvm_softkeys_give_row(1); CHECK(vkvm_softkeys_enabled());
    vkvm_softkeys_give_row(0); CHECK(!vkvm_softkeys_enabled());
    ldev_softkeys_backend.labels(&c, "Back", "Menu");
    drive(&c, 0); CHECK(!ldev_softkeys_backend.available(&c));
    server = listen_at(path);
    drive(&c, 1000); peer = accept(server, NULL, NULL); CHECK(peer >= 0);
    drive(&c, 1000); drive(&c, 1000); drive(&c, 1000);
    n = (int)recv(peer, data, sizeof(data)-1, MSG_DONTWAIT); CHECK(n > 0); data[n] = 0;
    CHECK(!strcmp(data, "hello 1 example.app\ntitle microMIDP\nlabels Back\tMenu\t\t\n"));
    CHECK(events == 1 && ldev_softkeys_backend.available(&c));
    ldev_softkeys_backend.labels(&c, "Back", "Menu"); drive(&c, 1000);
    CHECK(recv(peer, data, sizeof(data), MSG_DONTWAIT) < 0);
    ldev_softkeys_foreground(&c, 0); drive(&c, 1000);
    n = (int)recv(peer, data, sizeof(data)-1, MSG_DONTWAIT); CHECK(n > 0); data[n] = 0;
    CHECK(!strcmp(data, "clear\n"));
    close(peer); close(server); unlink(path); drive(&c, 1000); drive(&c, 1000);
    CHECK(!ldev_softkeys_backend.available(&c) && events == 2);
    ldev_softkeys_foreground(&c, 1); server = listen_at(path);
    drive(&c, 2000); peer = accept(server, NULL, NULL); CHECK(peer >= 0);
    drive(&c, 2000); drive(&c, 2000); drive(&c, 2000);
    n = (int)recv(peer, data, sizeof(data)-1, MSG_DONTWAIT); CHECK(n > 0); data[n] = 0;
    CHECK(!strcmp(data, "hello 1 example.app\ntitle microMIDP\nlabels Back\tMenu\t\t\n"));
    ldev_softkeys_close(&c); close(peer); close(server); unlink(path); rmdir(dir);
    vkvm_softkeys_give_row(1); vkvm_softkeys_register(NULL, NULL);
    CHECK(!vkvm_softkeys_available() && !vkvm_softkeys_enabled());
    vkvm_softkeys_give_row(0);
    puts("softkeys socket: passed"); return 0;
}
