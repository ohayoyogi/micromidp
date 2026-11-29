/*
 * Unit tests for the device-independent parts of micromidp-linuxdev.
 *
 * Built with the host compiler and run by `make test`; needs no VM, no phoneME build and
 * no device. The argument is the keymaps directory, whose shipped files are checked to
 * parse.
 */

#include "ldev_audio.h"
#include "ldev_cmd.h"
#include "ldev_display.h"
#include "ldev_dialog_protocol.h"
#include "ldev_softkeys_protocol.h"
#include "ldev_dialog.h"
#include "ldev_evdev.h"
#include "ldev_input.h"
#include "ldev_keymap.h"
#include "ldev_keys.h"
#include "ldev_policy.h"
#include "ldev_surface.h"
#include "vkvm_dialog.h"

#include <javacall_keypress.h>

#include <dirent.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/socket.h>
#include <sys/un.h>

static int failures;
static int checks;

#define CHECK(cond) do { \
    checks++; \
    if (!(cond)) { \
        failures++; \
        fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
    } \
} while (0)

static int dialog_requests, dialog_cancels, dialog_events, dialog_sink_fail;
static int dialog_request(void *user, uint32_t id, int constraints, unsigned max_size,
                          const char *label, const char *text) {
    (void)user; (void)id; (void)constraints; (void)max_size; (void)label; (void)text;
    dialog_requests++;
    return 0;
}
static void dialog_cancel(void *user, uint32_t id) {
    (void)user; (void)id; dialog_cancels++;
}
static int dialog_sink(void *user, uint32_t id, const char *text) {
    (void)user; (void)id; (void)text; dialog_events++; return dialog_sink_fail;
}
static void test_dialog_state(void) {
    const vkvm_dialog_backend backend = { dialog_request, dialog_cancel, NULL };
    vkvm_dialog d;
    uint32_t id;
    vkvm_dialog_init(&d, NULL, NULL, dialog_sink, NULL);
    CHECK(!vkvm_dialog_available(&d));
    CHECK(vkvm_dialog_request(&d, 0, 10, "", "old") == 0);
    vkvm_dialog_init(&d, &backend, NULL, dialog_sink, NULL);
    CHECK(vkvm_dialog_available(&d));
    CHECK(vkvm_dialog_request(&d, 0x20000, 10, "", "old") == 0);
    id = vkvm_dialog_request(&d, 0, 10, "", "old");
    CHECK(id != 0 && dialog_requests == 1);
    CHECK(vkvm_dialog_request(&d, 0, 10, "", "") == 0);
    CHECK(vkvm_dialog_complete(&d, id + 1, "bad") != 0);
    dialog_sink_fail = 1;
    CHECK(vkvm_dialog_complete(&d, id, "new") != 0 && d.active == id);
    dialog_sink_fail = 0;
    CHECK(vkvm_dialog_complete(&d, id, "new") == 0 && d.active == 0);
    CHECK(dialog_events == 2);
    CHECK(vkvm_dialog_complete(&d, id, "stale") != 0);
    id = vkvm_dialog_request(&d, 0, 10, "", "old");
    vkvm_dialog_cancel(&d, id + 1);
    CHECK(d.active == id && dialog_cancels == 0);
    vkvm_dialog_cancel(&d, id);
    CHECK(d.active == 0 && dialog_cancels == 1);
    CHECK(vkvm_dialog_complete(&d, id, "stale") != 0);
    d.serial = UINT32_MAX;
    CHECK(vkvm_dialog_request(&d, 0, 10, "", "") == 0);
}

static char dialog_result[100];
static int socket_sink(void *user, uint32_t id, const char *text) {
    (void)user; (void)id;
    snprintf(dialog_result, sizeof(dialog_result), "%s", text ? text : "<cancel>");
    return dialog_sink_fail;
}
static void test_dialog_socket(void) {
    char dir[] = "/tmp/mmdlg-XXXXXX", path[108], data[512];
    const char *old = getenv("XDG_RUNTIME_DIR");
    char *saved = old ? strdup(old) : NULL;
    struct sockaddr_un addr;
    struct pollfd pfd;
    vkvm_dialog port;
    ldev_dialog client;
    uint32_t id;
    int server, peer, n;
    CHECK(mkdtemp(dir) != NULL);
    snprintf(path, sizeof(path), "%s/bananui-input-dialog", dir);
    server = socket(AF_UNIX, SOCK_STREAM, 0);
    memset(&addr, 0, sizeof(addr)); addr.sun_family = AF_UNIX;
    snprintf(addr.sun_path, sizeof(addr.sun_path), "%s", path);
    CHECK(server >= 0 && bind(server, (struct sockaddr *)&addr, sizeof(addr)) == 0);
    CHECK(listen(server, 1) == 0);
    CHECK(setenv("XDG_RUNTIME_DIR", dir, 1) == 0);
    vkvm_dialog_init(&port, &ldev_dialog_backend, &client, socket_sink, NULL);
    ldev_dialog_init(&client, &port, "micromidp.test");
    id = vkvm_dialog_request(&port, 0x10000, 12, "label", "old\ntext");
    CHECK(id != 0);
    peer = accept(server, NULL, NULL);
    CHECK(peer >= 0);
    CHECK(ldev_dialog_poll_prepare(&client, &pfd) == 1);
    CHECK(poll(&pfd, 1, 1000) > 0);
    ldev_dialog_poll_dispatch(&client, pfd.revents);
    n = (int)read(peer, data, sizeof(data)-1);
    CHECK(n > 0);
    if (n > 0) {
        data[n] = 0;
        CHECK(strcmp(data, "hello 1 micromidp.test\nedit 1 any password 12\tlabel\told\\ntext\n") == 0);
    }
    {
        const char reply[] = "hello 1\nopen 1\ndone 1\tkana\\tOK\n";
        CHECK(write(peer, reply, sizeof(reply)-1) == (ssize_t)(sizeof(reply)-1));
    }
    dialog_sink_fail = 1;
    CHECK(ldev_dialog_poll_prepare(&client, &pfd) == 1 && poll(&pfd, 1, 1000) > 0);
    ldev_dialog_poll_dispatch(&client, pfd.revents);
    CHECK(strcmp(dialog_result, "kana\tOK") == 0 && port.active == id);
    dialog_sink_fail = 0;
    ldev_dialog_poll_prepare(&client, &pfd);
    CHECK(!port.active);
    id = vkvm_dialog_request(&port, 0, 12, "", "");
    CHECK(id != 0);
    vkvm_dialog_cancel(&port, id);
    CHECK(ldev_dialog_poll_prepare(&client, &pfd) == 1 && poll(&pfd, 1, 1000) > 0);
    ldev_dialog_poll_dispatch(&client, pfd.revents);
    n = (int)read(peer, data, sizeof(data)-1);
    CHECK(n > 0);
    if (n > 0) {
        data[n] = 0;
        CHECK(strcmp(data, "edit 2 any - 12\t\t\ncancel 2\n") == 0);
    }
    id = vkvm_dialog_request(&port, 0, 12, "", "");
    CHECK(id != 0);
    close(peer);
    CHECK(ldev_dialog_poll_prepare(&client, &pfd) == 1 && poll(&pfd, 1, 1000) > 0);
    ldev_dialog_poll_dispatch(&client, pfd.revents);
    ldev_dialog_poll_prepare(&client, &pfd);
    CHECK(strcmp(dialog_result, "<cancel>") == 0 && !port.active);
    ldev_dialog_close(&client); close(server); unlink(path);
    CHECK(vkvm_dialog_request(&port, 0, 12, "", "old") == 0);
    server = socket(AF_UNIX, SOCK_STREAM, 0);
    CHECK(server >= 0 && bind(server, (struct sockaddr *)&addr, sizeof(addr)) == 0);
    CHECK(listen(server, 1) == 0);
    id = vkvm_dialog_request(&port, 0, 12, "", "old");
    CHECK(id == 4);
    peer = accept(server, NULL, NULL);
    CHECK(peer >= 0);
    CHECK(ldev_dialog_poll_prepare(&client, &pfd) == 1 && poll(&pfd, 1, 1000) > 0);
    ldev_dialog_poll_dispatch(&client, pfd.revents);
    n = (int)read(peer, data, sizeof(data)-1);
    CHECK(n > 0);
    if (n > 0) {
        data[n] = 0;
        CHECK(strcmp(data, "hello 1 micromidp.test\nedit 4 any - 12\t\told\n") == 0);
    }
    vkvm_dialog_cancel(&port, id);
    ldev_dialog_close(&client); close(peer); close(server); unlink(path);
    rmdir(dir);
    if (saved) { setenv("XDG_RUNTIME_DIR", saved, 1); free(saved); }
    else unsetenv("XDG_RUNTIME_DIR");
}

static void test_dialog_protocol(void) {
    char line[8194];
    CHECK(ldev_dialog_edit_line(line, sizeof(line), 42, 0x10000 | 0x40000,
                                100, "A\tB", "kana\n\\") > 0);
    CHECK(strcmp(line, "edit 42 any password,sensitive 100\tA\\tB\tkana\\n\\\\\n") == 0);
    CHECK(ldev_dialog_edit_line(line, sizeof(line), 1, 2, 9, "", "123") > 0);
    CHECK(strcmp(line, "edit 1 number - 9\t\t123\n") == 0);
    CHECK(ldev_dialog_edit_line(line, sizeof(line), 1, 1, 9, "", "") > 0 &&
          strcmp(line, "edit 1 email - 9\t\t\n") == 0);
    CHECK(ldev_dialog_edit_line(line, sizeof(line), 1, 3, 9, "", "") > 0 &&
          strcmp(line, "edit 1 phone - 9\t\t\n") == 0);
    CHECK(ldev_dialog_edit_line(line, sizeof(line), 1, 4, 9, "", "") > 0 &&
          strcmp(line, "edit 1 url - 9\t\t\n") == 0);
    CHECK(ldev_dialog_edit_line(line, sizeof(line), 1, 0x20000, 9, "", "") < 0);
    CHECK(ldev_dialog_edit_line(line, 10, 1, 0, 9, "", "") < 0);
    CHECK(ldev_dialog_edit_line(line, sizeof(line), 1, 5 | 0x80000 | 0x100000 | 0x200000, 1, "", "") > 0);
    CHECK(strcmp(line, "edit 1 decimal no-predict,caps-word,caps-sentence 1\t\t\n") == 0);
    CHECK(ldev_dialog_edit_line(line, sizeof(line), 0, 0, 1, "", "") < 0);
    CHECK(ldev_dialog_edit_line(line, sizeof(line), 1, 6, 1, "", "") < 0);
    CHECK(ldev_dialog_valid_utf8("\xe3\x81\x8b\xf0\x9f\x98\x80"));
    CHECK(!ldev_dialog_valid_utf8("\xc0\x80"));
    CHECK(!ldev_dialog_valid_utf8("\xed\xa0\x80"));
    CHECK(!ldev_dialog_valid_utf8("\xf4\x90\x80\x80"));
    CHECK(!ldev_dialog_valid_utf8("\xe3\x81"));
    {
        char text[8193];
        int prefix = ldev_dialog_edit_line(line, sizeof(line), 1, 0, 1, "", "");
        CHECK(prefix > 0);
        memset(text, 'x', sizeof(text));
        text[8192 - prefix] = 0;
        CHECK(ldev_dialog_edit_line(line, sizeof(line), 1, 0, 1, "", text) == 8192);
        text[8192 - prefix] = 'x';
        text[8193 - prefix] = 0;
        CHECK(ldev_dialog_edit_line(line, sizeof(line), 1, 0, 1, "", text) < 0);
    }
}

static void test_softkeys_protocol(void) {
    char line[4098], long_label[4097];
    const char *labels[4] = {"戻る", "A\tB\nC\r\\", "", ""};
    CHECK(ldev_softkeys_labels_line(line, sizeof(line), labels) > 0);
    CHECK(strcmp(line, "labels 戻る\tA\\tB\\nC\\r\\\\\t\t\n") == 0);
    CHECK(ldev_softkeys_labels_line(line, 10, labels) < 0);
    labels[0] = "\xc0\x80";
    CHECK(ldev_softkeys_labels_line(line, sizeof(line), labels) < 0);
    memset(long_label, 'x', sizeof(long_label));
    long_label[4086] = 0; /* 7-byte prefix and three tabs make 4096. */
    labels[0] = long_label; labels[1] = "";
    CHECK(ldev_softkeys_labels_line(line, sizeof(line), labels) == 4097);
    long_label[4086] = 'x'; long_label[4087] = 0;
    CHECK(ldev_softkeys_labels_line(line, sizeof(line), labels) < 0);
    labels[0] = "bad\001";
    CHECK(ldev_softkeys_labels_line(line, sizeof(line), labels) < 0);
    labels[0] = NULL;
    CHECK(ldev_softkeys_labels_line(line, sizeof(line), labels) < 0);
}

/* ------------------------------------------------------------------ keys */

static void test_keys(void) {
    int k;

    CHECK(ldev_key_parse("DIGIT_7") == LDEV_KEY_DIGIT_7);
    CHECK(ldev_key_parse("HASH") == LDEV_KEY_HASH);
    CHECK(ldev_key_parse("hash") == LDEV_KEY_NONE);
    CHECK(strcmp(ldev_key_name(LDEV_KEY_SOFT2), "SOFT2") == 0);

    CHECK(ldev_key_to_javacall(LDEV_KEY_DIGIT_0, &k) && k == '0');
    CHECK(ldev_key_to_javacall(LDEV_KEY_DIGIT_9, &k) && k == '9');
    CHECK(ldev_key_to_javacall(LDEV_KEY_STAR, &k) && k == JAVACALL_KEY_ASTERISK);
    CHECK(ldev_key_to_javacall(LDEV_KEY_HASH, &k) && k == JAVACALL_KEY_POUND);
    CHECK(ldev_key_to_javacall(LDEV_KEY_OK, &k) && k == JAVACALL_KEY_SELECT);
    CHECK(ldev_key_to_javacall(LDEV_KEY_SOFT1, &k) && k == JAVACALL_KEY_SOFT1);
    CHECK(ldev_key_to_javacall(LDEV_KEY_BACK, &k) && k == JAVACALL_KEY_CLEAR);
    CHECK(ldev_key_to_javacall(LDEV_KEY_CALL, &k) && k == JAVACALL_KEY_SEND);
    CHECK(!ldev_key_to_javacall(LDEV_KEY_END, &k));
    CHECK(!ldev_key_to_javacall(LDEV_KEY_SOFT3, &k));
    CHECK(!ldev_key_to_javacall(LDEV_KEY_SOFT4, &k));
}

/* ------------------------------------------------------------------ keymap */

static void test_keymap(const char *dir) {
    ldev_keymap m;
    char err[200];
    DIR *d;
    struct dirent *e;
    int files = 0;

    ldev_keymap_clear(&m);
    CHECK(m.lid_code == -1);
    CHECK(ldev_keymap_parse_line(&m, "key 116 END  # power", err, sizeof(err)) == 0);
    CHECK(ldev_keymap_lookup(&m, 116) == LDEV_KEY_END);
    CHECK(ldev_keymap_parse_line(&m, "key 0x67 UP", err, sizeof(err)) == 0);
    CHECK(ldev_keymap_lookup(&m, 103) == LDEV_KEY_UP);
    CHECK(ldev_keymap_parse_line(&m, "key 116 NONE", err, sizeof(err)) == 0);
    CHECK(ldev_keymap_lookup(&m, 116) == LDEV_KEY_NONE);
    CHECK(ldev_keymap_parse_line(&m, "   # only a comment", err, sizeof(err)) == 0);
    CHECK(ldev_keymap_parse_line(&m, "", err, sizeof(err)) == 0);
    CHECK(ldev_keymap_parse_line(&m, "key 99999 UP", err, sizeof(err)) != 0);
    CHECK(ldev_keymap_parse_line(&m, "key 5 FIVE", err, sizeof(err)) != 0);
    CHECK(ldev_keymap_parse_line(&m, "key 5", err, sizeof(err)) != 0);
    CHECK(ldev_keymap_parse_line(&m, "bogus 1 2", err, sizeof(err)) != 0);
    CHECK(ldev_keymap_lookup(&m, -1) == LDEV_KEY_NONE);
    CHECK(ldev_keymap_lookup(&m, 100000) == LDEV_KEY_NONE);

    CHECK(ldev_keymap_parse_line(&m, "lid 0", err, sizeof(err)) == 0);
    CHECK(m.lid_code == 0 && m.lid_closed_value == 1);
    CHECK(ldev_keymap_parse_line(&m, "lid 0 closed=0", err, sizeof(err)) == 0);
    CHECK(m.lid_closed_value == 0);
    CHECK(ldev_keymap_parse_line(&m, "lid 0 shut", err, sizeof(err)) != 0);

    CHECK(ldev_keymap_device_wanted(&m, "anything"));
    CHECK(ldev_keymap_parse_line(&m, "device matrix keypad # with spaces", err,
                                 sizeof(err)) == 0);
    CHECK(strcmp(m.devices[0], "matrix keypad") == 0);
    CHECK(ldev_keymap_device_wanted(&m, "my matrix keypad 67"));
    CHECK(!ldev_keymap_device_wanted(&m, "qpnp_pon"));

    /* Every shipped keymap parses. */
    d = opendir(dir);
    CHECK(d != NULL);
    while (d != NULL && (e = readdir(d)) != NULL) {
        char path[512];
        size_t n = strlen(e->d_name);

        if (n < 7 || strcmp(e->d_name + n - 7, ".keymap") != 0) {
            continue;
        }
        snprintf(path, sizeof(path), "%s/%s", dir, e->d_name);
        ldev_keymap_clear(&m);
        if (ldev_keymap_load(&m, path, err, sizeof(err)) != 0) {
            fprintf(stderr, "  %s\n", err);
            CHECK(0);
        }
        CHECK(ldev_keymap_lookup(&m, 2) == LDEV_KEY_DIGIT_1);
        files++;
    }
    if (d != NULL) {
        closedir(d);
    }
    CHECK(files >= 2);
}

/* ------------------------------------------------------------------ surface */

static void make_surface(ldev_surface *s, unsigned char *mem, int w, int h, int bpp,
                         int stride, unsigned ro, unsigned go, unsigned bo,
                         unsigned rl, unsigned gl, unsigned bl, unsigned ao, unsigned al) {
    memset(s, 0, sizeof(*s));
    s->mem = mem;
    s->width = w;
    s->height = h;
    s->bpp = bpp;
    s->stride = stride;
    s->red.offset = ro;   s->red.length = rl;
    s->green.offset = go; s->green.length = gl;
    s->blue.offset = bo;  s->blue.length = bl;
    s->transp.offset = ao; s->transp.length = al;
}

static void test_surface_formats(void) {
    unsigned char mem[64];
    unsigned char r, g, b;
    ldev_surface s;
    char why[160];

    /* XRGB8888: white stays full-scale white, not 0xF8. */
    make_surface(&s, mem, 4, 2, 32, 16, 16, 8, 0, 8, 8, 8, 0, 0);
    CHECK(ldev_surface_check(&s, why, sizeof(why)) == 0);
    CHECK(ldev_surface_encode(&s, 0xFFFF) == 0x00FFFFFF);
    CHECK(ldev_surface_encode(&s, 0xF800) == 0x00FF0000);
    CHECK(ldev_surface_encode(&s, 0x07E0) == 0x0000FF00);
    CHECK(ldev_surface_encode(&s, 0x001F) == 0x000000FF);
    CHECK(ldev_surface_encode(&s, 0x0000) == 0);

    /* ABGR8888 (red in the first byte) with alpha forced opaque. */
    make_surface(&s, mem, 4, 2, 32, 16, 0, 8, 16, 8, 8, 8, 24, 8);
    CHECK(ldev_surface_encode(&s, 0xF800) == 0xFF0000FF);
    CHECK(ldev_surface_encode(&s, 0x001F) == 0xFFFF0000);

    /* RGB565 passes through unchanged. */
    make_surface(&s, mem, 4, 2, 16, 8, 11, 5, 0, 5, 6, 5, 0, 0);
    CHECK(ldev_surface_encode(&s, 0x1234) == 0x1234);
    mem[0] = 0x00; mem[1] = 0xF8;
    ldev_surface_decode(&s, mem, &r, &g, &b);
    CHECK(r == 0xFF && g == 0 && b == 0);

    /* RGB888, 24 bpp: decode what was encoded. */
    make_surface(&s, mem, 4, 2, 24, 12, 16, 8, 0, 8, 8, 8, 0, 0);
    {
        unsigned v = ldev_surface_encode(&s, 0x07E0);
        mem[0] = (unsigned char) v; mem[1] = (unsigned char) (v >> 8);
        mem[2] = (unsigned char) (v >> 16);
        ldev_surface_decode(&s, mem, &r, &g, &b);
        CHECK(r == 0 && g == 0xFF && b == 0);
    }

    /* Rejections. */
    make_surface(&s, mem, 4, 2, 8, 4, 5, 2, 0, 3, 3, 2, 0, 0);
    CHECK(ldev_surface_check(&s, why, sizeof(why)) != 0);
    make_surface(&s, mem, 4, 2, 32, 8, 16, 8, 0, 8, 8, 8, 0, 0);   /* stride too small */
    CHECK(ldev_surface_check(&s, why, sizeof(why)) != 0);
    make_surface(&s, mem, 4, 2, 32, 16, 16, 8, 0, 10, 10, 10, 0, 0); /* 10-bit fields */
    CHECK(ldev_surface_check(&s, why, sizeof(why)) != 0);
    make_surface(&s, mem, 4, 2, 16, 8, 12, 5, 0, 5, 6, 5, 0, 0);   /* red past bit 15 */
    CHECK(ldev_surface_check(&s, why, sizeof(why)) != 0);
}

static void test_layout_and_blit(void) {
    ldev_surface s;
    ldev_layout l;
    static unsigned char mem[480 * 4 * 854];
    static uint16_t src[240 * 320];
    int y0, y1, x, y;

    make_surface(&s, mem, 480, 854, 32, 480 * 4, 16, 8, 0, 8, 8, 8, 0, 0);

    /* The KYF31 candidate: 240x320 doubles to 480x640 with 107 rows above. */
    CHECK(ldev_layout_compute(&l, &s, 240, 320, LDEV_SCALE_INTEGER) == 0);
    CHECK(l.dst_w == 480 && l.dst_h == 640 && l.dst_x == 0 && l.dst_y == 107);
    ldev_layout_free(&l);

    CHECK(ldev_layout_compute(&l, &s, 176, 208, LDEV_SCALE_FIT) == 0);
    CHECK(l.dst_w == 480 && l.dst_h == 567 && l.dst_y == (854 - 567) / 2);
    ldev_layout_free(&l);

    CHECK(ldev_layout_compute(&l, &s, 176, 208, LDEV_SCALE_INTEGER) == 0);
    CHECK(l.dst_w == 352 && l.dst_h == 416);
    ldev_layout_free(&l);

    CHECK(ldev_layout_compute(&l, &s, 240, 320, LDEV_SCALE_NONE) == 0);
    CHECK(l.dst_w == 240 && l.dst_x == 120);
    ldev_layout_free(&l);
    CHECK(ldev_layout_compute(&l, &s, 960, 320, LDEV_SCALE_NONE) != 0);
    ldev_layout_free(&l);

    /* A fixed factor: 2x of 240x320 in 480x678 (192x271 at 2.5), centred; 1.5x; and a
     * factor too large for the surface shrinks to fit. */
    {
        ldev_surface t = s;
        t.width = 480; t.height = 678; t.stride = 480 * 4;
        CHECK(ldev_layout_compute(&l, &t, 240, 320, LDEV_SCALE_FIXED + 200) == 0);
        CHECK(l.dst_w == 480 && l.dst_h == 640 && l.dst_x == 0 && l.dst_y == 19);
        ldev_layout_free(&l);
        CHECK(ldev_layout_compute(&l, &t, 240, 320, LDEV_SCALE_FIXED + 150) == 0);
        CHECK(l.dst_w == 360 && l.dst_h == 480 && l.dst_x == 60);
        ldev_layout_free(&l);
        CHECK(ldev_layout_compute(&l, &t, 240, 320, LDEV_SCALE_FIXED + 300) == 0);
        CHECK(l.dst_w == 480 && l.dst_h == 640);
        ldev_layout_free(&l);
    }

    /* Larger than the panel in INTEGER mode: shrinks rather than failing. */
    CHECK(ldev_layout_compute(&l, &s, 960, 960, LDEV_SCALE_INTEGER) == 0);
    CHECK(l.dst_w == 480 && l.dst_h == 480);
    ldev_layout_free(&l);

    /* Blit: a partial flush of rows 10..11 writes exactly output rows 20..23 (+107). */
    for (y = 0; y < 320; y++) {
        for (x = 0; x < 240; x++) {
            src[y * 240 + x] = (uint16_t) (y == 10 ? 0xF800 : y == 11 ? 0x001F : 0x07E0);
        }
    }
    ldev_surface_fill(&s, 0);
    CHECK(ldev_layout_compute(&l, &s, 240, 320, LDEV_SCALE_INTEGER) == 0);
    ldev_blit_rgb565(&s, &l, src, 240 * 2, 10, 11, &y0, &y1);
    CHECK(y0 == 107 + 20 && y1 == 107 + 23);
    {
        const uint32_t *px = (const uint32_t *) mem;
        CHECK(px[(107 + 19) * 480 + 5] == 0);               /* untouched */
        CHECK(px[(107 + 20) * 480 + 5] == 0x00FF0000);
        CHECK(px[(107 + 21) * 480 + 479] == 0x00FF0000);
        CHECK(px[(107 + 22) * 480 + 0] == 0x000000FF);
        CHECK(px[(107 + 23) * 480 + 0] == 0x000000FF);
        CHECK(px[(107 + 24) * 480 + 0] == 0);               /* untouched */
    }

    /* Full-frame blit fills every scaled row and none of the borders. */
    ldev_surface_fill(&s, 0);
    ldev_blit_rgb565(&s, &l, src, 240 * 2, 0, 319, &y0, &y1);
    CHECK(y0 == 107 && y1 == 107 + 639);
    {
        const uint32_t *px = (const uint32_t *) mem;
        CHECK(px[106 * 480] == 0 && px[(107 + 640) * 480] == 0);
        CHECK(px[107 * 480] == 0x0000FF00 && px[(107 + 639) * 480 + 479] == 0x0000FF00);
    }
    /* Out-of-range rows are clipped, not written. */
    ldev_blit_rgb565(&s, &l, src, 240 * 2, 400, 500, &y0, &y1);
    CHECK(y0 == -1 && y1 == -1);
    ldev_layout_free(&l);
}

/* The 32 bpp fast path must match the generic encoder for every RGB565 value, and the
 * reused rows of a fractional scale-up must equal what a fresh conversion would write. */
static void test_blit_fast32(void) {
    static unsigned char mem[576 * 4 * 813];
    static uint16_t src[256 * 256];
    ldev_surface s;
    ldev_layout l;
    int y0, y1, x, y, bad = 0;

    for (x = 0; x < 65536; x++) src[x] = (uint16_t) x;
    make_surface(&s, mem, 256, 256, 32, 256 * 4, 16, 8, 0, 8, 8, 8, 24, 8);   /* ARGB8888 */
    CHECK(ldev_layout_compute(&l, &s, 256, 256, LDEV_SCALE_NONE) == 0);
    ldev_blit_rgb565(&s, &l, src, 256 * 2, 0, 255, &y0, &y1);
    for (x = 0; x < 65536; x++) bad += ((const uint32_t *) mem)[x] != ldev_surface_encode(&s, (uint16_t) x);
    CHECK(bad == 0);
    ldev_layout_free(&l);

    for (x = 0; x < 240 * 320; x++) src[x] = (uint16_t) (x * 2654435761u >> 16);
    make_surface(&s, mem, 576, 813, 32, 576 * 4, 16, 8, 0, 8, 8, 8, 0, 0);    /* XRGB8888 */
    ldev_surface_fill(&s, 0);
    CHECK(ldev_layout_compute(&l, &s, 240, 320, LDEV_SCALE_FIT) == 0);
    ldev_blit_rgb565(&s, &l, src, 240 * 2, 0, 319, &y0, &y1);
    for (y = 0; y < l.dst_h; y++) {
        int sy = (int) ((long) y * l.src_h / l.dst_h);
        const uint32_t *row = (const uint32_t *) (mem + (size_t) (l.dst_y + y) * s.stride) + l.dst_x;
        for (x = 0; x < l.dst_w; x++) {
            bad += row[x] != ldev_surface_encode(&s, src[sy * 240 + l.col_map[x]]);
        }
    }
    CHECK(bad == 0);
    ldev_layout_free(&l);
}

/* ------------------------------------------------------------------ tracker */

static struct { ldev_key key; ldev_key_state state; } emitted[64];
static int nemitted;

static void record(ldev_key key, ldev_key_state state, int source, int code, void *user) {
    (void) source; (void) code; (void) user;
    if (nemitted < 64) {
        emitted[nemitted].key = key;
        emitted[nemitted].state = state;
        nemitted++;
    }
}

static void test_tracker(void) {
    ldev_tracker t;

    ldev_tracker_init(&t, record, NULL);
    nemitted = 0;

    /* Two raw keys on two sources for one logical key: one DOWN, one UP. */
    ldev_tracker_raw(&t, 0, 28, LDEV_KEY_OK, LDEV_DOWN);
    ldev_tracker_raw(&t, 1, 96, LDEV_KEY_OK, LDEV_DOWN);
    ldev_tracker_raw(&t, 0, 28, LDEV_KEY_OK, LDEV_UP);
    CHECK(nemitted == 1 && emitted[0].state == LDEV_DOWN);
    CHECK(ldev_tracker_key_down(&t, LDEV_KEY_OK));
    ldev_tracker_raw(&t, 1, 96, LDEV_KEY_OK, LDEV_UP);
    CHECK(nemitted == 2 && emitted[1].state == LDEV_UP);

    /* Unmatched release and repeat are dropped; a double press counts once. */
    nemitted = 0;
    ldev_tracker_raw(&t, 0, 5, LDEV_KEY_DIGIT_4, LDEV_UP);
    ldev_tracker_raw(&t, 0, 5, LDEV_KEY_DIGIT_4, LDEV_REPEAT);
    CHECK(nemitted == 0);
    ldev_tracker_raw(&t, 0, 5, LDEV_KEY_DIGIT_4, LDEV_DOWN);
    ldev_tracker_raw(&t, 0, 5, LDEV_KEY_DIGIT_4, LDEV_DOWN);
    ldev_tracker_raw(&t, 0, 5, LDEV_KEY_DIGIT_4, LDEV_REPEAT);
    CHECK(nemitted == 2 && emitted[1].state == LDEV_REPEAT);
    ldev_tracker_raw(&t, 0, 5, LDEV_KEY_DIGIT_4, LDEV_UP);
    CHECK(nemitted == 3 && !ldev_tracker_key_down(&t, LDEV_KEY_DIGIT_4));

    /* Unmapped keys do nothing. */
    nemitted = 0;
    ldev_tracker_raw(&t, 0, 200, LDEV_KEY_NONE, LDEV_DOWN);
    CHECK(nemitted == 0 && !ldev_tracker_raw_down(&t, 0, 200));

    /* Simultaneous keys, then release_all: UP for each, and a held key's later release
     * and repeat do nothing. */
    nemitted = 0;
    ldev_tracker_raw(&t, 0, 103, LDEV_KEY_UP, LDEV_DOWN);
    ldev_tracker_raw(&t, 0, 6, LDEV_KEY_DIGIT_5, LDEV_DOWN);
    CHECK(nemitted == 2);
    ldev_tracker_release_all(&t);
    CHECK(nemitted == 4 && emitted[2].state == LDEV_UP && emitted[3].state == LDEV_UP);
    ldev_tracker_raw(&t, 0, 103, LDEV_KEY_UP, LDEV_REPEAT);
    ldev_tracker_raw(&t, 0, 103, LDEV_KEY_UP, LDEV_UP);
    CHECK(nemitted == 4);

    /* The release goes to the key recorded at press time, even if the map changed. */
    nemitted = 0;
    ldev_tracker_raw(&t, 0, 59, LDEV_KEY_SOFT1, LDEV_DOWN);
    ldev_tracker_raw(&t, 0, 59, LDEV_KEY_SOFT2, LDEV_UP);
    CHECK(nemitted == 2 && emitted[1].key == LDEV_KEY_SOFT1 && emitted[1].state == LDEV_UP);

    /* Out-of-range input is ignored. */
    ldev_tracker_raw(&t, LDEV_INPUT_SOURCES, 1, LDEV_KEY_UP, LDEV_DOWN);
    ldev_tracker_raw(&t, 0, LDEV_KEYMAP_CODES, LDEV_KEY_UP, LDEV_DOWN);
    CHECK(nemitted == 2);
}

/* ------------------------------------------------------------------ policy */

static void test_policy(void) {
    ldev_policy p;

    ldev_policy_init(&p, LDEV_END_EXIT, LDEV_LID_PAUSE);
    CHECK(ldev_policy_key(&p, LDEV_KEY_DIGIT_1, LDEV_DOWN) == LDEV_ACT_FORWARD);
    CHECK(ldev_policy_key(&p, LDEV_KEY_DIGIT_1, LDEV_REPEAT) == LDEV_ACT_FORWARD);
    CHECK(ldev_policy_key(&p, LDEV_KEY_DIGIT_1, LDEV_UP) == LDEV_ACT_FORWARD);
    CHECK(ldev_policy_key(&p, LDEV_KEY_DIGIT_1, LDEV_UP) == 0);        /* already up */

    /* END: exit once, never forwarded. */
    CHECK(ldev_policy_key(&p, LDEV_KEY_END, LDEV_DOWN) == LDEV_ACT_EXIT);
    CHECK(ldev_policy_key(&p, LDEV_KEY_END, LDEV_UP) == 0);
    CHECK(ldev_policy_key(&p, LDEV_KEY_END, LDEV_DOWN) == 0);         /* pending */
    ldev_policy_session_reset(&p);
    CHECK(ldev_policy_key(&p, LDEV_KEY_END, LDEV_DOWN) == LDEV_ACT_EXIT);

    /* Lid: start-up open does nothing; close and open do the full set. */
    CHECK(ldev_policy_lid(&p, LDEV_LID_OPEN) == 0);
    CHECK(ldev_policy_key(&p, LDEV_KEY_OK, LDEV_DOWN) == LDEV_ACT_FORWARD);
    CHECK(ldev_policy_lid(&p, LDEV_LID_CLOSED) ==
          (LDEV_ACT_RELEASE_ALL | LDEV_ACT_BLANK | LDEV_ACT_PAUSE));
    CHECK(ldev_policy_lid(&p, LDEV_LID_CLOSED) == 0);
    /* The release of a key pressed before closing still reaches the MIDlet. */
    CHECK(ldev_policy_key(&p, LDEV_KEY_OK, LDEV_UP) == LDEV_ACT_FORWARD);
    /* Keys pressed while closed do not, and neither do their releases. */
    CHECK(ldev_policy_key(&p, LDEV_KEY_DIGIT_2, LDEV_DOWN) == 0);
    CHECK(ldev_policy_key(&p, LDEV_KEY_DIGIT_2, LDEV_UP) == 0);
    CHECK(ldev_policy_lid(&p, LDEV_LID_OPEN) ==
          (LDEV_ACT_UNBLANK | LDEV_ACT_REDRAW | LDEV_ACT_RELEASE_ALL | LDEV_ACT_RESUME));

    /* UNKNOWN after CLOSED undoes the close. */
    ldev_policy_lid(&p, LDEV_LID_CLOSED);
    CHECK(ldev_policy_lid(&p, LDEV_LID_UNKNOWN) & LDEV_ACT_RESUME);

    /* blank: no pause and no resume. */
    ldev_policy_init(&p, LDEV_END_IGNORE, LDEV_LID_BLANK);
    CHECK(ldev_policy_lid(&p, LDEV_LID_CLOSED) == (LDEV_ACT_RELEASE_ALL | LDEV_ACT_BLANK));
    CHECK(ldev_policy_lid(&p, LDEV_LID_OPEN) ==
          (LDEV_ACT_UNBLANK | LDEV_ACT_REDRAW | LDEV_ACT_RELEASE_ALL));
    CHECK(ldev_policy_key(&p, LDEV_KEY_END, LDEV_DOWN) == 0);

    /* none: the lid changes nothing and keys keep flowing. */
    ldev_policy_init(&p, LDEV_END_EXIT, LDEV_LID_NONE);
    CHECK(ldev_policy_lid(&p, LDEV_LID_CLOSED) == 0);
    CHECK(ldev_policy_key(&p, LDEV_KEY_DIGIT_3, LDEV_DOWN) == LDEV_ACT_FORWARD);

    {
        ldev_end_action e;
        ldev_lid_action l;
        CHECK(ldev_policy_parse_end("ignore", &e) == 0 && e == LDEV_END_IGNORE);
        CHECK(ldev_policy_parse_end("kill", &e) != 0);
        CHECK(ldev_policy_parse_lid("blank", &l) == 0 && l == LDEV_LID_BLANK);
        CHECK(ldev_policy_parse_lid("sleep", &l) != 0);
    }
}

/* ------------------------------------------------------------------ commands */

static ldev_cmd ran[16];
static int nran;

static void collect(const ldev_cmd *c, void *user) {
    (void) user;
    if (nran < 16) {
        ran[nran++] = *c;
    }
}

static void test_cmd(void) {
    ldev_cmd c;
    ldev_cmd_source src;
    char err[160];
    int fds[2];
    const char *script = "tap DIGIT_5 120\n# comment\nwait 100\nlid closed\nbogus\nquit";

    CHECK(ldev_cmd_parse("key SOFT1 down", &c, err, sizeof(err)) == 1);
    CHECK(c.type == LDEV_CMD_KEY && c.key == LDEV_KEY_SOFT1 && c.state == LDEV_DOWN);
    CHECK(ldev_cmd_parse("key UP repeat # held", &c, err, sizeof(err)) == 1);
    CHECK(c.state == LDEV_REPEAT);
    CHECK(ldev_cmd_parse("tap HASH", &c, err, sizeof(err)) == 1);
    CHECK(c.type == LDEV_CMD_TAP && c.ms == 80);
    CHECK(ldev_cmd_parse("lid unknown", &c, err, sizeof(err)) == 1 && c.lid == LDEV_LID_UNKNOWN);
    CHECK(ldev_cmd_parse("snap /tmp/x.ppm", &c, err, sizeof(err)) == 1 &&
          strcmp(c.arg, "/tmp/x.ppm") == 0);
    CHECK(ldev_cmd_parse("launch suite 3", &c, err, sizeof(err)) == 1 &&
          strcmp(c.arg, "3") == 0);
    CHECK(ldev_cmd_parse("launch manager", &c, err, sizeof(err)) == 1 &&
          strcmp(c.arg, "manager") == 0);
    CHECK(ldev_cmd_parse("echo  hello world ", &c, err, sizeof(err)) == 1 &&
          strcmp(c.arg, "hello world") == 0);
    CHECK(ldev_cmd_parse("ime done \xe3\x81\x82", &c, err, sizeof(err)) == 1 &&
          c.type == LDEV_CMD_IME && strcmp(c.arg, "done \xe3\x81\x82") == 0);
    CHECK(ldev_cmd_parse("ime cancel", &c, err, sizeof(err)) == 1 &&
          c.type == LDEV_CMD_IME && strcmp(c.arg, "cancel") == 0);
    CHECK(ldev_cmd_parse("input off", &c, err, sizeof(err)) == 1 &&
          c.type == LDEV_CMD_INPUT && c.on == 0);
    CHECK(ldev_cmd_parse("display on # back", &c, err, sizeof(err)) == 1 &&
          c.type == LDEV_CMD_DISPLAY && c.on == 1);
    CHECK(ldev_cmd_parse("redraw", &c, err, sizeof(err)) == 1 && c.type == LDEV_CMD_REDRAW);
    CHECK(ldev_cmd_parse("freeze", &c, err, sizeof(err)) == 1 && c.type == LDEV_CMD_FREEZE);
    CHECK(ldev_cmd_parse("thaw", &c, err, sizeof(err)) == 1 && c.type == LDEV_CMD_THAW);
    CHECK(ldev_cmd_parse("freeze now", &c, err, sizeof(err)) < 0);
    CHECK(ldev_cmd_parse("input", &c, err, sizeof(err)) < 0);
    CHECK(ldev_cmd_parse("display dim", &c, err, sizeof(err)) < 0);
    CHECK(ldev_cmd_parse("   ", &c, err, sizeof(err)) == 0);
    CHECK(ldev_cmd_parse("key FOO down", &c, err, sizeof(err)) < 0);
    CHECK(ldev_cmd_parse("key UP sideways", &c, err, sizeof(err)) < 0);
    CHECK(ldev_cmd_parse("wait soon", &c, err, sizeof(err)) < 0);
    CHECK(ldev_cmd_parse("pause now", &c, err, sizeof(err)) < 0);

    /* A source: lines run until a wait, then resume once its time has come. */
    CHECK(pipe(fds) == 0);
    CHECK(write(fds[1], script, strlen(script)) == (ssize_t) strlen(script));
    close(fds[1]);
    memset(&src, 0, sizeof(src));
    src.fd = fds[0];
    snprintf(src.label, sizeof(src.label), "test");
    ldev_cmd_read(&src);
    CHECK(src.eof);
    nran = 0;
    CHECK(ldev_cmd_run(&src, 1000, collect, NULL) == 1100);
    CHECK(nran == 1 && ran[0].type == LDEV_CMD_TAP && ran[0].ms == 120);
    CHECK(ldev_cmd_run(&src, 1050, collect, NULL) == 1100 && nran == 1);
    CHECK(ldev_cmd_run(&src, 1100, collect, NULL) == 0);
    /* "bogus" is reported and skipped; the unterminated last line still runs. */
    CHECK(nran == 3 && ran[1].type == LDEV_CMD_LID && ran[2].type == LDEV_CMD_QUIT);
    CHECK(ldev_cmd_finished(&src));
    ldev_cmd_close(&src);
}

/* ------------------------------------------------------------------ evdev decoding */

static ldev_lid lids[8];
static int nlids;

static void record_lid(ldev_lid lid, void *user) {
    (void) user;
    if (nlids < 8) {
        lids[nlids++] = lid;
    }
}

static struct input_event ev(int type, int code, int value) {
    struct input_event e;
    memset(&e, 0, sizeof(e));
    e.type = (unsigned short) type;
    e.code = (unsigned short) code;
    e.value = value;
    return e;
}

static void test_evdev(void) {
    ldev_keymap m;
    ldev_tracker t;
    ldev_evdev e;
    ldev_evdev_ctx ctx;
    struct input_event evs[16];
    char err[160];
    int fds[2], n = 0;

    ldev_keymap_clear(&m);
    ldev_keymap_parse_line(&m, "key 116 END", err, sizeof(err));
    ldev_keymap_parse_line(&m, "key 6 DIGIT_5", err, sizeof(err));
    ldev_keymap_parse_line(&m, "lid 0", err, sizeof(err));
    ldev_tracker_init(&t, record, NULL);
    memset(&ctx, 0, sizeof(ctx));
    ctx.tracker = &t;
    ctx.lid = record_lid;

    CHECK(pipe(fds) == 0);
    fcntl(fds[0], F_SETFL, O_NONBLOCK);
    ldev_evdev_attach_fd(&e, fds[0], "pipe", 2, &m);

    evs[n++] = ev(EV_KEY, 6, 1);
    evs[n++] = ev(EV_SYN, SYN_REPORT, 0);
    evs[n++] = ev(EV_KEY, 6, 2);
    evs[n++] = ev(EV_KEY, 6, 0);
    evs[n++] = ev(EV_KEY, 30, 1);           /* unmapped */
    evs[n++] = ev(EV_SW, 0, 1);             /* lid closed */
    evs[n++] = ev(EV_SW, 5, 1);             /* another switch: ignored */
    evs[n++] = ev(EV_SYN, SYN_DROPPED, 0);
    evs[n++] = ev(EV_KEY, 116, 1);          /* inside the drop: discarded */
    evs[n++] = ev(EV_SYN, SYN_REPORT, 0);
    evs[n++] = ev(EV_KEY, 116, 1);
    evs[n++] = ev(EV_SW, 0, 0);             /* lid open */

    nemitted = 0;
    nlids = 0;
    /* Split a record across two writes, as a pipe may deliver it. */
    CHECK(write(fds[1], evs, sizeof(evs[0]) * 3 + 5) == (ssize_t) (sizeof(evs[0]) * 3 + 5));
    CHECK(ldev_evdev_read(&e, &ctx) == 0);
    CHECK(nemitted == 2);                   /* DOWN, REPEAT; the UP is still partial */
    CHECK(write(fds[1], (char *) evs + sizeof(evs[0]) * 3 + 5,
                sizeof(evs[0]) * (size_t) (n - 3) - 5) ==
          (ssize_t) (sizeof(evs[0]) * (size_t) (n - 3) - 5));
    CHECK(ldev_evdev_read(&e, &ctx) == 0);

    CHECK(nemitted == 4);
    CHECK(emitted[0].key == LDEV_KEY_DIGIT_5 && emitted[0].state == LDEV_DOWN);
    CHECK(emitted[1].state == LDEV_REPEAT);
    CHECK(emitted[2].state == LDEV_UP);
    CHECK(emitted[3].key == LDEV_KEY_END && emitted[3].state == LDEV_DOWN);
    CHECK(nlids == 2 && lids[0] == LDEV_LID_CLOSED && lids[1] == LDEV_LID_OPEN);

    close(fds[1]);
    CHECK(ldev_evdev_read(&e, &ctx) == -1);  /* end of replay */
    ldev_evdev_close(&e, &ctx);
    CHECK(nemitted == 5 && emitted[4].key == LDEV_KEY_END && emitted[4].state == LDEV_UP);

    /* Inverted lid polarity. */
    ldev_keymap_parse_line(&m, "lid 0 closed=0", err, sizeof(err));
    CHECK(pipe(fds) == 0);
    fcntl(fds[0], F_SETFL, O_NONBLOCK);
    ldev_evdev_attach_fd(&e, fds[0], "pipe2", 3, &m);
    evs[0] = ev(EV_SW, 0, 0);
    CHECK(write(fds[1], evs, sizeof(evs[0])) == (ssize_t) sizeof(evs[0]));
    nlids = 0;
    ldev_evdev_read(&e, &ctx);
    CHECK(nlids == 1 && lids[0] == LDEV_LID_CLOSED);
    /* A pipe has no EVIOCGRAB: grabbing it is a no-op, not a failure. */
    CHECK(ldev_evdev_grab(&e, 1) == 0 && !e.grabbed);
    CHECK(ldev_evdev_grab(&e, 0) == 0 && !e.grabbed);
    close(fds[1]);
    ldev_evdev_close(&e, &ctx);
}

/* ------------------------------------------------------------------ audio spec */

static void test_audio_spec(void) {
    char err[160];

    CHECK(ldev_audio_configure("none", err, sizeof(err)) == 0);
    CHECK(ldev_audio_configure("alsa", err, sizeof(err)) == 0);
    /* Commas and '=' after the colon belong to the ALSA device name. */
    CHECK(ldev_audio_configure("alsa:plughw:1,0", err, sizeof(err)) == 0);
    CHECK(ldev_audio_configure("alsa,channels=1,buffer_ms=40:file:FILE=/tmp/x,FORMAT=raw",
                               err, sizeof(err)) == 0);
    CHECK(ldev_audio_configure("alsa,channels=3", err, sizeof(err)) != 0);
    CHECK(ldev_audio_configure("alsa,buffer_ms=5:hw:0,0", err, sizeof(err)) != 0);
    CHECK(ldev_audio_configure("wav:/tmp/a,b.wav", err, sizeof(err)) == 0);
    CHECK(ldev_audio_configure("wav", err, sizeof(err)) != 0);
    CHECK(ldev_audio_configure("oss:/dev/dsp", err, sizeof(err)) != 0);
}

/* ------------------------------------------------------------------ presenter resize */

static int display_commits;

static int count_commit(ldev_display *d, int y0, int y1) {
    (void) d; (void) y0; (void) y1;
    display_commits++;
    return 0;
}

static int surface_pixel(const ldev_surface *s, int x, int y, int r, int g, int b) {
    unsigned char actual_r, actual_g, actual_b;
    ldev_surface_decode(s, s->mem + y * s->stride + x * (s->bpp / 8),
                        &actual_r, &actual_g, &actual_b);
    return actual_r == r && actual_g == g && actual_b == b;
}

static void test_presenter_resize(void) {
    char err[200];
    uint16_t pixels[] = {0xf800, 0x07e0, 0x001f, 0xffff};
    ldev_display *d = ldev_display_open("sim:8x10", "micromidp", err, sizeof(err));
    ldev_surface next;
    unsigned char *old;
    int commits;

    CHECK(d != NULL);
    if (!d) return;
    d->commit = count_commit;
    CHECK(ldev_presenter_init(d, 2, 2, LDEV_SCALE_INTEGER, err, sizeof(err)) == 0);
    ldev_presenter_present(pixels, 2, 2, 0, 1, NULL);
    CHECK(surface_pixel(&d->surf, 0, 0, 0, 0, 0));
    CHECK(surface_pixel(&d->surf, 0, 1, 255, 0, 0));
    CHECK(surface_pixel(&d->surf, 4, 5, 255, 255, 255));

    /* Configure/scale replaces the staging allocation and reuses the last MIDP frame. */
    old = d->surf.mem;
    next = d->surf;
    next.width = 4; next.height = 8; next.stride = 16;
    next.mem = calloc(1, 128);
    CHECK(next.mem != NULL);
    CHECK(ldev_presenter_resize(d, &next) == 0);
    free(old);
    CHECK(surface_pixel(&d->surf, 0, 1, 0, 0, 0));
    CHECK(surface_pixel(&d->surf, 0, 2, 255, 0, 0));
    CHECK(surface_pixel(&d->surf, 2, 4, 255, 255, 255));
    pixels[0] = 0xffff;
    ldev_presenter_present(pixels, 2, 2, 0, 0, NULL);
    CHECK(surface_pixel(&d->surf, 0, 2, 255, 255, 255));
    CHECK(surface_pixel(&d->surf, 0, 4, 0, 0, 255));

    /* A busy/idle status also survives a resize, before the first MIDlet frame. */
    ldev_presenter_status(0xf800);
    CHECK(ldev_presenter_resize(d, &next) == 0);
    CHECK(surface_pixel(&d->surf, 0, 0, 255, 0, 0));
    ldev_presenter_set_hold(1);
    commits = display_commits;
    CHECK(ldev_presenter_resize(d, &next) == 0);
    ldev_presenter_present(pixels, 2, 2, 0, 1, NULL);
    CHECK(display_commits == commits);
    ldev_presenter_set_hold(0);
    CHECK(display_commits == commits + 1);
    CHECK(surface_pixel(&d->surf, 0, 2, 255, 255, 255));
    ldev_presenter_set_blank(1);
    commits = display_commits;
    CHECK(ldev_presenter_resize(d, &next) == 0);
    CHECK(display_commits == commits);
    ldev_presenter_set_blank(0);
    CHECK(surface_pixel(&d->surf, 0, 2, 255, 255, 255));
    ldev_presenter_shutdown();

    CHECK(ldev_presenter_init(d, 2, 2, LDEV_SCALE_NONE, err, sizeof(err)) == 0);
    next.width = next.height = 1;
    CHECK(ldev_presenter_resize(d, &next) != 0);
    CHECK(d->surf.width == 4 && d->surf.height == 8);
    ldev_presenter_shutdown();
    /* This harness replaced sim's allocation; sim itself never resizes. */
    free(d->surf.mem);
    d->priv = NULL;
    d->close(d);
    CHECK(ldev_display_open("wayland", "micromidp", err, sizeof(err)) == NULL);
    CHECK(strstr(err, "disabled at build time") != NULL);
}

int main(int argc, char **argv) {
    test_dialog_state();
    test_dialog_socket();
    test_dialog_protocol();
    test_softkeys_protocol();
    test_keys();
    test_keymap(argc > 1 ? argv[1] : "keymaps");
    test_surface_formats();
    test_layout_and_blit();
    test_blit_fast32();
    test_tracker();
    test_policy();
    test_cmd();
    test_evdev();
    test_audio_spec();
    test_presenter_resize();

    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
