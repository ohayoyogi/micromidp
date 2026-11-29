/*
 * feedbackd's org.sigxcpu.Feedback.Haptic.Vibrate(s app_id, a(du) pattern) on the session bus.
 * libdbus-1 is dlopen()ed, like libasound in ldev_audio.c, so the runtime still starts on
 * systems without it. Only the opening check waits for the bus (200 ms at most); vibration
 * calls are sent with NO_REPLY and never block the VM thread.
 */
#include "ldev_feedback_dbus.h"

#include <dlfcn.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* The few libdbus ABI pieces we use (stable since libdbus 1.0). */
typedef struct DBusConnection DBusConnection;
typedef struct DBusMessage DBusMessage;
typedef struct { void *a, *b; unsigned c; unsigned d : 1; void *e; } DBusError;
typedef struct { void *d1, *d2; uint32_t d3; int d4, d5, d6, d7, d8, d9, d10, d11, pad1; void *pad2, *pad3; } DBusMessageIter;
typedef uint32_t dbus_bool_t;
enum { DBUS_BUS_SESSION = 0 };
#define T_STRING  ((int) 's')
#define T_DOUBLE  ((int) 'd')
#define T_UINT32  ((int) 'u')
#define T_BOOLEAN ((int) 'b')
#define T_ARRAY   ((int) 'a')
#define T_STRUCT  ((int) 'r')
#define T_INVALID 0

#define FB_NAME  "org.sigxcpu.Feedback"
#define FB_PATH  "/org/sigxcpu/Feedback"
#define FB_IFACE "org.sigxcpu.Feedback.Haptic"

static struct {
    void *lib;
    void (*error_init)(DBusError *);
    void (*error_free)(DBusError *);
    DBusConnection *(*bus_get_private)(int, DBusError *);
    void (*set_exit_on_disconnect)(DBusConnection *, dbus_bool_t);
    void (*connection_close)(DBusConnection *);
    void (*connection_unref)(DBusConnection *);
    dbus_bool_t (*send)(DBusConnection *, DBusMessage *, uint32_t *);
    void (*flush)(DBusConnection *);
    DBusMessage *(*send_block)(DBusConnection *, DBusMessage *, int, DBusError *);
    DBusMessage *(*new_call)(const char *, const char *, const char *, const char *);
    void (*set_no_reply)(DBusMessage *, dbus_bool_t);
    void (*message_unref)(DBusMessage *);
    dbus_bool_t (*append_args)(DBusMessage *, int, ...);
    dbus_bool_t (*get_args)(DBusMessage *, DBusError *, int, ...);
    void (*iter_init_append)(DBusMessage *, DBusMessageIter *);
    dbus_bool_t (*iter_append_basic)(DBusMessageIter *, int, const void *);
    dbus_bool_t (*iter_open)(DBusMessageIter *, int, const char *, DBusMessageIter *);
    dbus_bool_t (*iter_close)(DBusMessageIter *, DBusMessageIter *);
} d;

struct ldev_feedback_dbus {
    DBusConnection *conn;
    char app_id[128];
};

static int load(void) {
    if (d.lib) return 0;
    void *lib = dlopen("libdbus-1.so.3", RTLD_NOW | RTLD_LOCAL);
    if (!lib) return -1;
#define SYM(field, name) if (!(*(void **) &d.field = dlsym(lib, name))) goto fail
    SYM(error_init, "dbus_error_init");
    SYM(error_free, "dbus_error_free");
    SYM(bus_get_private, "dbus_bus_get_private");
    SYM(set_exit_on_disconnect, "dbus_connection_set_exit_on_disconnect");
    SYM(connection_close, "dbus_connection_close");
    SYM(connection_unref, "dbus_connection_unref");
    SYM(send, "dbus_connection_send");
    SYM(flush, "dbus_connection_flush");
    SYM(send_block, "dbus_connection_send_with_reply_and_block");
    SYM(new_call, "dbus_message_new_method_call");
    SYM(set_no_reply, "dbus_message_set_no_reply");
    SYM(message_unref, "dbus_message_unref");
    SYM(append_args, "dbus_message_append_args");
    SYM(get_args, "dbus_message_get_args");
    SYM(iter_init_append, "dbus_message_iter_init_append");
    SYM(iter_append_basic, "dbus_message_iter_append_basic");
    SYM(iter_open, "dbus_message_iter_open_container");
    SYM(iter_close, "dbus_message_iter_close_container");
#undef SYM
    d.lib = lib;
    return 0;
fail:
    dlclose(lib);
    memset(&d, 0, sizeof(d));
    return -1;
}

static int has_owner(DBusConnection *conn) {
    const char *name = FB_NAME;
    dbus_bool_t owned = 0;
    DBusError err;
    DBusMessage *msg = d.new_call("org.freedesktop.DBus", "/org/freedesktop/DBus",
                                  "org.freedesktop.DBus", "NameHasOwner");
    DBusMessage *reply;
    if (!msg) return 0;
    d.append_args(msg, T_STRING, &name, T_INVALID);
    d.error_init(&err);
    reply = d.send_block(conn, msg, 200, &err);
    d.message_unref(msg);
    if (reply) {
        if (!d.get_args(reply, &err, T_BOOLEAN, &owned, T_INVALID)) owned = 0;
        d.message_unref(reply);
    }
    d.error_free(&err);
    return owned != 0;
}

ldev_feedback_dbus *ldev_feedback_dbus_open(const char *app_id) {
    DBusError err;
    DBusConnection *conn;
    ldev_feedback_dbus *fb;
    if (!getenv("DBUS_SESSION_BUS_ADDRESS") || load() != 0) return NULL;
    d.error_init(&err);
    /* Private: no one else's dispatching or exit-on-disconnect policy applies to it. */
    conn = d.bus_get_private(DBUS_BUS_SESSION, &err);
    d.error_free(&err);
    if (!conn) return NULL;
    d.set_exit_on_disconnect(conn, 0);
    if (!has_owner(conn) || !(fb = calloc(1, sizeof(*fb)))) {
        d.connection_close(conn);
        d.connection_unref(conn);
        return NULL;
    }
    fb->conn = conn;
    strncpy(fb->app_id, app_id && *app_id ? app_id : "org.bananui.Micromidp", sizeof(fb->app_id) - 1);
    return fb;
}

static int vibrate(ldev_feedback_dbus *fb, unsigned milliseconds) {
    DBusMessage *msg = d.new_call(FB_NAME, FB_PATH, FB_IFACE, "Vibrate");
    DBusMessageIter it, arr, st;
    const char *id = fb->app_id;
    double amplitude = 1.0;
    uint32_t ms = milliseconds;
    int ok;
    if (!msg) return -1;
    d.iter_init_append(msg, &it);
    ok = d.iter_append_basic(&it, T_STRING, &id) &&
         d.iter_open(&it, T_ARRAY, "(du)", &arr);
    if (ok && milliseconds) {
        ok = d.iter_open(&arr, T_STRUCT, NULL, &st) &&
             d.iter_append_basic(&st, T_DOUBLE, &amplitude) &&
             d.iter_append_basic(&st, T_UINT32, &ms) &&
             d.iter_close(&arr, &st);
    }
    ok = ok && d.iter_close(&it, &arr);
    if (ok) {
        d.set_no_reply(msg, 1);
        ok = d.send(fb->conn, msg, NULL);
        if (ok) d.flush(fb->conn);
    }
    d.message_unref(msg);
    return ok ? 0 : -1;
}

int ldev_feedback_dbus_play(ldev_feedback_dbus *fb, unsigned milliseconds) {
    if (!fb || milliseconds == 0 || milliseconds > 10000) return -1;
    return vibrate(fb, milliseconds);
}

void ldev_feedback_dbus_stop(ldev_feedback_dbus *fb) {
    if (fb) vibrate(fb, 0);
}

void ldev_feedback_dbus_close(ldev_feedback_dbus *fb) {
    if (!fb) return;
    d.connection_close(fb->conn);
    d.connection_unref(fb->conn);
    free(fb);
}
