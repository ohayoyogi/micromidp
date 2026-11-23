/*
 * Wayland display and physical-key input, using xdg-shell and wl_shm.
 *
 * The presenter writes a private staging surface. Only the event loop copies it into
 * a released SHM buffer; VM flushes never wait for a frame callback or buffer release.
 * There are at most two SHM buffers, including across resize/scale changes. Each is
 * repopulated in full, so partial MIDP flushes cannot resurrect an older frame.
 *
 * With wp_fractional_scale_v1 and wp_viewporter the buffer has the output's own pixel
 * size (192x271 logical at 2.5 is 480x678) and a viewport maps it back to the logical
 * size, so the compositor copies it 1:1 instead of resampling an integer-scaled buffer.
 */
#define _GNU_SOURCE
#include "ldev_display.h"
#include "ldev_log.h"
#include "xdg-shell-client-protocol.h"
#ifdef LDEV_WAYLAND_FRACTIONAL
#include "viewporter-client-protocol.h"
#include "fractional-scale-v1-client-protocol.h"
#endif

#include <wayland-client.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

typedef struct {
    struct wl_buffer *proxy;
    unsigned char *mem;
    size_t size;
    int width, height, busy;
} shm_buffer;

typedef struct output {
    struct output *next;
    struct wl_output *proxy;
    uint32_t name;
    int scale, pending_scale, entered;
} output;

typedef struct {
    ldev_display *d;
    struct wl_display *connection;
    struct wl_registry *registry;
    struct wl_callback *initial_sync, *frame;
    struct wl_compositor *compositor;
    struct wl_shm *shm;
    struct xdg_wm_base *shell;
    struct wl_surface *surface;
    struct xdg_surface *xdg_surface;
    struct xdg_toplevel *toplevel;
    struct wl_seat *seat;
    struct wl_keyboard *keyboard;
    uint32_t seat_name, compositor_name, shm_name, shell_name;
#ifdef LDEV_WAYLAND_FRACTIONAL
    struct wp_viewporter *viewporter;
    struct wp_fractional_scale_manager_v1 *fraction_manager;
    struct wp_viewport *viewport;
    struct wp_fractional_scale_v1 *fraction;
#endif
    int scale120, applied120; /* preferred fractional scale (1/120ths), 0 = none yet */
    output *outputs;
    shm_buffer buffers[2];
    int registry_done, configured, fullscreen, closed, reading, dirty;
    int width, height, scale; /* logical window size and current output scale */
    ldev_tracker *tracker;
    const ldev_keymap *map;
    const int *input_enabled;
    const char *app_id;
    int source, log_raw, focused;
    int repeat_key, repeat_rate, repeat_delay;
    long long repeat_at;
} wayland;

static int fail(wayland *w, const char *reason) {
    if (!w->closed) {
        ldev_log("wayland: %s\n", reason);
    }
    w->closed = 1;
    return -1;
}

/* Focus/text-input boundary: a future zwp_text_input_v3 adapter can enable/disable
 * text input here. Physical keys remain on the shared tracker/keymap/policy path. */
static void keyboard_focus(wayland *w, int focused) {
    w->focused = focused;
    w->repeat_key = -1;
    if (w->tracker != NULL) {
        ldev_tracker_release_source(w->tracker, w->source);
    }
}

static void raw_key(wayland *w, uint32_t code, int value) {
    ldev_key key;
    if (!w->focused || w->tracker == NULL || !*w->input_enabled ||
        code >= LDEV_KEYMAP_CODES) {
        return;
    }
    key = ldev_keymap_lookup(w->map, (int) code);
    if (w->log_raw) {
        ldev_log("raw wayland key code %u value %d -> %s\n", code, value,
                 ldev_key_name(key));
    }
    /* wl_keyboard codes already use the evdev numbering, with no XKB +8 offset. */
    ldev_tracker_raw(w->tracker, w->source, (int) code, key, value);
}

static void keymap_event(void *data, struct wl_keyboard *keyboard, uint32_t format,
                         int32_t fd, uint32_t size) {
    /* Physical keypad mappings deliberately ignore the XKB symbols/layout. Text and
     * IME composition will use text-input, rather than translating these keys twice. */
    (void) data; (void) keyboard; (void) format; (void) size;
    close(fd);
}

static void keyboard_enter(void *data, struct wl_keyboard *keyboard, uint32_t serial,
                           struct wl_surface *surface, struct wl_array *keys) {
    wayland *w = data;
    (void) keyboard; (void) serial; (void) keys;
    /* Ignore keys held across a focus change, just as tracker_release_all does. */
    keyboard_focus(w, surface == w->surface);
}

static void keyboard_leave(void *data, struct wl_keyboard *keyboard, uint32_t serial,
                           struct wl_surface *surface) {
    (void) keyboard; (void) serial; (void) surface;
    keyboard_focus(data, 0);
}

static void keyboard_key(void *data, struct wl_keyboard *keyboard, uint32_t serial,
                         uint32_t time, uint32_t key, uint32_t state) {
    wayland *w = data;
    (void) keyboard; (void) serial; (void) time;
    raw_key(w, key, state == WL_KEYBOARD_KEY_STATE_PRESSED ? LDEV_DOWN : LDEV_UP);
    if (state == WL_KEYBOARD_KEY_STATE_PRESSED && w->focused &&
        w->tracker != NULL && key < LDEV_KEYMAP_CODES &&
        ldev_tracker_raw_down(w->tracker, w->source, (int) key)) {
        w->repeat_key = (int) key;
        w->repeat_at = ldev_now_ms() + w->repeat_delay;
    } else if (key == (uint32_t) w->repeat_key) {
        w->repeat_key = -1;
    }
}

static void keyboard_modifiers(void *data, struct wl_keyboard *keyboard, uint32_t serial,
                               uint32_t depressed, uint32_t latched, uint32_t locked,
                               uint32_t group) {
    (void) data; (void) keyboard; (void) serial; (void) depressed;
    (void) latched; (void) locked; (void) group;
}

static void keyboard_repeat(void *data, struct wl_keyboard *keyboard,
                            int32_t rate, int32_t delay) {
    wayland *w = data;
    (void) keyboard;
    w->repeat_rate = rate > 0 ? rate : 0;
    w->repeat_delay = delay > 0 ? delay : 0;
    w->repeat_key = -1;
}

static const struct wl_keyboard_listener keyboard_listener = {
    .keymap = keymap_event, .enter = keyboard_enter, .leave = keyboard_leave,
    .key = keyboard_key, .modifiers = keyboard_modifiers, .repeat_info = keyboard_repeat
};

static void seat_capabilities(void *data, struct wl_seat *seat, uint32_t caps) {
    wayland *w = data;
    if ((caps & WL_SEAT_CAPABILITY_KEYBOARD) && w->keyboard == NULL) {
        w->keyboard = wl_seat_get_keyboard(seat);
        if (w->keyboard == NULL) {
            fail(w, "cannot create keyboard");
            return;
        }
        wl_keyboard_add_listener(w->keyboard, &keyboard_listener, w);
    } else if (!(caps & WL_SEAT_CAPABILITY_KEYBOARD) && w->keyboard != NULL) {
        keyboard_focus(w, 0);
        if (wl_keyboard_get_version(w->keyboard) >= 3) {
            wl_keyboard_release(w->keyboard);
        } else {
            wl_keyboard_destroy(w->keyboard);
        }
        w->keyboard = NULL;
    }
}

static void seat_name(void *data, struct wl_seat *seat, const char *name) {
    (void) data; (void) seat; (void) name;
}

static const struct wl_seat_listener seat_listener = {
    .capabilities = seat_capabilities, .name = seat_name
};

static void output_geometry(void *data, struct wl_output *proxy, int32_t x, int32_t y,
                            int32_t pw, int32_t ph, int32_t subpixel,
                            const char *make, const char *model, int32_t transform) {
    (void) data; (void) proxy; (void) x; (void) y; (void) pw; (void) ph;
    (void) subpixel; (void) make; (void) model; (void) transform;
}

static void output_mode(void *data, struct wl_output *proxy, uint32_t flags,
                        int32_t width, int32_t height, int32_t refresh) {
    (void) data; (void) proxy; (void) flags; (void) width; (void) height; (void) refresh;
}

static void output_done(void *data, struct wl_output *proxy) {
    output *o = data;
    (void) proxy;
    o->scale = o->pending_scale;
}

static void output_scale(void *data, struct wl_output *proxy, int32_t scale) {
    output *o = data;
    (void) proxy;
    o->pending_scale = scale > 0 ? scale : 1;
}

static const struct wl_output_listener output_listener = {
    .geometry = output_geometry, .mode = output_mode,
    .done = output_done, .scale = output_scale
};

static void surface_enter(void *data, struct wl_surface *surface, struct wl_output *proxy) {
    wayland *w = data;
    output *o;
    (void) surface;
    for (o = w->outputs; o != NULL; o = o->next) {
        if (o->proxy == proxy) o->entered = 1;
    }
}

static void surface_leave(void *data, struct wl_surface *surface, struct wl_output *proxy) {
    wayland *w = data;
    output *o;
    (void) surface;
    for (o = w->outputs; o != NULL; o = o->next) {
        if (o->proxy == proxy) o->entered = 0;
    }
}

static const struct wl_surface_listener surface_listener = {
    .enter = surface_enter, .leave = surface_leave
};

static void shell_ping(void *data, struct xdg_wm_base *shell, uint32_t serial) {
    (void) data;
    xdg_wm_base_pong(shell, serial);
}

static const struct xdg_wm_base_listener shell_listener = { .ping = shell_ping };

static void registry_global(void *data, struct wl_registry *registry, uint32_t name,
                            const char *interface, uint32_t version) {
    wayland *w = data;
    if (strcmp(interface, "wl_compositor") == 0 && !w->compositor && version >= 3) {
        w->compositor = wl_registry_bind(registry, name, &wl_compositor_interface, 3);
        w->compositor_name = name;
    } else if (strcmp(interface, "wl_shm") == 0 && !w->shm) {
        w->shm = wl_registry_bind(registry, name, &wl_shm_interface, 1);
        w->shm_name = name;
    } else if (strcmp(interface, "xdg_wm_base") == 0 && !w->shell) {
        w->shell = wl_registry_bind(registry, name, &xdg_wm_base_interface, 1);
        w->shell_name = name;
        if (w->shell) xdg_wm_base_add_listener(w->shell, &shell_listener, w);
    } else if (strcmp(interface, "wl_seat") == 0 && !w->seat) {
        w->seat = wl_registry_bind(registry, name, &wl_seat_interface, version < 4 ? version : 4);
        w->seat_name = name;
        if (w->seat) wl_seat_add_listener(w->seat, &seat_listener, w);
#ifdef LDEV_WAYLAND_FRACTIONAL
    } else if (strcmp(interface, wp_viewporter_interface.name) == 0 && !w->viewporter) {
        w->viewporter = wl_registry_bind(registry, name, &wp_viewporter_interface, 1);
    } else if (strcmp(interface, wp_fractional_scale_manager_v1_interface.name) == 0 &&
               !w->fraction_manager) {
        w->fraction_manager = wl_registry_bind(registry, name,
                                               &wp_fractional_scale_manager_v1_interface, 1);
#endif
    } else if (strcmp(interface, "wl_output") == 0) {
        output *o = calloc(1, sizeof(*o));
        if (o == NULL) { fail(w, "out of memory for output"); return; }
        o->name = name;
        o->scale = o->pending_scale = 1;
        o->proxy = wl_registry_bind(registry, name, &wl_output_interface, version < 2 ? version : 2);
        if (o->proxy == NULL) { free(o); fail(w, "cannot bind output"); return; }
        o->next = w->outputs;
        w->outputs = o;
        wl_output_add_listener(o->proxy, &output_listener, o);
    }
}

static void registry_remove(void *data, struct wl_registry *registry, uint32_t name) {
    wayland *w = data;
    output **at;
    (void) registry;
    for (at = &w->outputs; *at != NULL; at = &(*at)->next) {
        output *o = *at;
        if (o->name == name) {
            *at = o->next;
            wl_output_destroy(o->proxy);
            free(o);
            return;
        }
    }
    if (w->seat && w->seat_name == name) {
        seat_capabilities(w, w->seat, 0);
        wl_seat_destroy(w->seat); /* seat bound at <=4, before release was introduced */
        w->seat = NULL;
    } else if (name == w->compositor_name || name == w->shm_name || name == w->shell_name) {
        fail(w, "required compositor global removed");
    }
}

static const struct wl_registry_listener registry_listener = {
    .global = registry_global, .global_remove = registry_remove
};

static void initial_done(void *data, struct wl_callback *callback, uint32_t serial) {
    wayland *w = data;
    (void) serial;
    wl_callback_destroy(callback);
    w->initial_sync = NULL;
    w->registry_done = 1;
}

static const struct wl_callback_listener initial_listener = { .done = initial_done };

static void surface_configure(void *data, struct xdg_surface *surface, uint32_t serial) {
    wayland *w = data;
    xdg_surface_ack_configure(surface, serial);
    w->configured = 1;
    w->dirty = 1;
}

static const struct xdg_surface_listener configure_listener = { .configure = surface_configure };

static void toplevel_configure(void *data, struct xdg_toplevel *toplevel,
                               int32_t width, int32_t height, struct wl_array *states) {
    wayland *w = data;
    (void) toplevel; (void) states;
    if (width > 0) w->width = width;
    if (height > 0) w->height = height;
}

static void toplevel_close(void *data, struct xdg_toplevel *toplevel) {
    (void) toplevel;
    fail(data, "window close requested");
}

static const struct xdg_toplevel_listener toplevel_listener = {
    .configure = toplevel_configure, .close = toplevel_close
};

#ifdef LDEV_WAYLAND_FRACTIONAL
static void preferred_scale(void *data, struct wp_fractional_scale_v1 *fraction, uint32_t scale) {
    wayland *w = data;
    (void) fraction;
    if (scale > 0 && scale <= 120 * 16 && (int) scale != w->scale120) {
        w->scale120 = (int) scale;
        w->dirty = 1;
    }
}

static const struct wp_fractional_scale_v1_listener fraction_listener = {
    .preferred_scale = preferred_scale
};
#endif

static int create_window(wayland *w) {
    if (!w->registry_done || w->surface) return 0;
    if (!w->compositor || !w->shm || !w->shell) {
        return fail(w, "need wl_compositor v3, wl_shm and xdg_wm_base");
    }
    w->surface = wl_compositor_create_surface(w->compositor);
    if (!w->surface) return fail(w, "cannot create surface");
    wl_surface_add_listener(w->surface, &surface_listener, w);
#ifdef LDEV_WAYLAND_FRACTIONAL
    if (w->viewporter && w->fraction_manager) {
        w->viewport = wp_viewporter_get_viewport(w->viewporter, w->surface);
        w->fraction = wp_fractional_scale_manager_v1_get_fractional_scale(w->fraction_manager,
                                                                         w->surface);
        if (!w->viewport || !w->fraction) return fail(w, "cannot create viewport");
        wp_fractional_scale_v1_add_listener(w->fraction, &fraction_listener, w);
    }
#endif
    w->xdg_surface = xdg_wm_base_get_xdg_surface(w->shell, w->surface);
    if (!w->xdg_surface) return fail(w, "cannot create xdg_surface");
    xdg_surface_add_listener(w->xdg_surface, &configure_listener, w);
    w->toplevel = xdg_surface_get_toplevel(w->xdg_surface);
    if (!w->toplevel) return fail(w, "cannot create toplevel");
    xdg_toplevel_add_listener(w->toplevel, &toplevel_listener, w);
    xdg_toplevel_set_app_id(w->toplevel, w->app_id ? w->app_id : "micromidp");
    xdg_toplevel_set_title(w->toplevel, "microMIDP");
    if (w->fullscreen) xdg_toplevel_set_fullscreen(w->toplevel, NULL);
    wl_surface_commit(w->surface); /* Initial empty commit requests the first configure. */
    return 0;
}

static void buffer_destroy(shm_buffer *b) {
    if (b->proxy) wl_buffer_destroy(b->proxy);
    if (b->mem) munmap(b->mem, b->size);
    memset(b, 0, sizeof(*b));
}

static void buffer_release(void *data, struct wl_buffer *proxy) {
    shm_buffer *b = data;
    (void) proxy;
    b->busy = 0;
}

static const struct wl_buffer_listener buffer_listener = { .release = buffer_release };

static int buffer_create(wayland *w, shm_buffer *b) {
    const char *runtime = getenv("XDG_RUNTIME_DIR");
    char *path;
    struct wl_shm_pool *pool;
    int fd;
    size_t size = (size_t) w->d->surf.stride * w->d->surf.height;
    if (!runtime || asprintf(&path, "%s/micromidp-shm-XXXXXX", runtime) < 0) return -1;
    fd = mkostemp(path, O_CLOEXEC);
    unlink(path);
    free(path);
    if (fd < 0) return -1;
    if (ftruncate(fd, (off_t) size) != 0) { close(fd); return -1; }
    b->mem = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (b->mem == MAP_FAILED) { b->mem = NULL; close(fd); return -1; }
    b->size = size;
    pool = wl_shm_create_pool(w->shm, fd, (int32_t) size);
    close(fd);
    if (pool) {
        b->proxy = wl_shm_pool_create_buffer(pool, 0, w->d->surf.width,
                    w->d->surf.height, w->d->surf.stride, WL_SHM_FORMAT_XRGB8888);
        wl_shm_pool_destroy(pool);
    }
    if (!b->proxy) { buffer_destroy(b); return -1; }
    b->width = w->d->surf.width;
    b->height = w->d->surf.height;
    wl_buffer_add_listener(b->proxy, &buffer_listener, b);
    return 0;
}

static void frame_done(void *data, struct wl_callback *callback, uint32_t time) {
    wayland *w = data;
    (void) time;
    wl_callback_destroy(callback);
    w->frame = NULL;
}

static const struct wl_callback_listener frame_listener = { .done = frame_done };

static int resize_surface(wayland *w) {
    output *o;
    int scale = 1;
    ldev_surface next = w->d->surf;
    unsigned char *old = next.mem;
    for (o = w->outputs; o != NULL; o = o->next) {
        if (o->entered && o->scale > scale) scale = o->scale;
    }
    /* Bound allocations and the signed 32-bit SHM pool size before multiplying. */
    if (w->scale120 > 0) {
        /* The protocol's rounding: physical size = round(logical * scale / 120). */
        long pw = ((long) w->width * w->scale120 + 60) / 120;
        long ph = ((long) w->height * w->scale120 + 60) / 120;
        if (pw > 8192 || ph > 8192) {
            return fail(w, "configured window exceeds 8192 physical pixels per axis");
        }
        next.width = (int) pw;
        next.height = (int) ph;
        scale = 1;
    } else {
        if (w->width > 8192 / scale || w->height > 8192 / scale) {
            return fail(w, "configured window exceeds 8192 physical pixels per axis");
        }
        next.width = w->width * scale;
        next.height = w->height * scale;
    }
    if (next.width < 1) next.width = 1;
    if (next.height < 1) next.height = 1;
    if (next.width == w->d->surf.width && next.height == w->d->surf.height &&
        w->scale == scale && w->applied120 == w->scale120) return 0;
    next.stride = next.width * 4;
    next.mem = calloc((size_t) next.stride, next.height);
    if (!next.mem) return fail(w, "out of memory resizing surface");
    if (ldev_presenter_resize(w->d, &next) != 0) {
        free(next.mem);
        return fail(w, "cannot place MIDP screen in configured window (try --scale integer)");
    }
    free(old);
    w->scale = scale;
    w->applied120 = w->scale120;
    if (w->scale120 > 0) {
        ldev_log("wayland: configure %dx%d logical, scale %d/120, buffer %dx%d\n",
                 w->width, w->height, w->scale120, next.width, next.height);
    } else {
        ldev_log("wayland: configure %dx%d logical, scale %d, buffer %dx%d\n",
                 w->width, w->height, scale, next.width, next.height);
    }
    return 0;
}

static int submit(wayland *w) {
    shm_buffer *b = NULL;
    int i;
    if (!w->configured || !w->dirty || w->frame || ldev_presenter_held()) return 0;
    for (i = 0; i < 2; i++) {
        if (!w->buffers[i].busy) { b = &w->buffers[i]; break; }
    }
    if (!b) return 0; /* Keep the newest staging frame until a buffer is released. */
    if (b->proxy && (b->width != w->d->surf.width || b->height != w->d->surf.height)) {
        buffer_destroy(b);
    }
    if (!b->proxy && buffer_create(w, b) != 0) return fail(w, "cannot allocate SHM buffer");
    memcpy(b->mem, w->d->surf.mem, b->size);
    w->frame = wl_surface_frame(w->surface);
    if (!w->frame) return fail(w, "cannot create frame callback");
    wl_callback_add_listener(w->frame, &frame_listener, w);
    wl_surface_set_buffer_scale(w->surface, w->scale);
#ifdef LDEV_WAYLAND_FRACTIONAL
    /* With a fractional scale the buffer is in output pixels; the viewport sizes it. */
    if (w->viewport) {
        if (w->applied120 > 0) wp_viewport_set_destination(w->viewport, w->width, w->height);
        else wp_viewport_set_destination(w->viewport, -1, -1);
    }
#endif
    xdg_surface_set_window_geometry(w->xdg_surface, 0, 0, w->width, w->height);
    wl_surface_attach(w->surface, b->proxy, 0, 0);
    wl_surface_damage(w->surface, 0, 0, w->width, w->height);
    wl_surface_commit(w->surface);
    b->busy = 1;
    w->dirty = 0;
    return 0;
}

static void repeat_tick(wayland *w) {
    long long now = ldev_now_ms();
    if (w->repeat_key < 0 || !w->repeat_rate) return;
    if (!w->focused || !w->tracker || !*w->input_enabled ||
        !ldev_tracker_raw_down(w->tracker, w->source, w->repeat_key)) {
        w->repeat_key = -1;
        return;
    }
    /* Wayland sends press/release only. Generate raw value 2 at the compositor's
     * repeat_info rate, once per tick, without a burst after a slow VM slice. */
    if (now >= w->repeat_at) {
        int interval = 1000 / w->repeat_rate;
        raw_key(w, (uint32_t) w->repeat_key, LDEV_REPEAT);
        w->repeat_at = now + (interval > 0 ? interval : 1);
    }
}

static long long wayland_next_deadline(ldev_display *d) {
    wayland *w = d->priv;
    return w->repeat_key >= 0 && w->repeat_rate ? w->repeat_at : -1;
}

static int wayland_prepare(ldev_display *d, struct pollfd *fd) {
    wayland *w = d->priv;
    if (wl_display_dispatch_pending(w->connection) < 0) return fail(w, "compositor disconnected");
    if (w->closed || create_window(w) != 0 || resize_surface(w) != 0) return -1;
    repeat_tick(w);
    if (submit(w) != 0) return -1;
    /* No roundtrip/dispatch (which can block) runs on the VM thread. The matching
     * dispatch below always completes or cancels this read before any VM slice. */
    while (wl_display_prepare_read(w->connection) != 0) {
        if (wl_display_dispatch_pending(w->connection) < 0 || w->closed) {
            return fail(w, "compositor disconnected");
        }
    }
    w->reading = 1;
    fd->fd = wl_display_get_fd(w->connection);
    fd->events = POLLIN;
    fd->revents = 0;
    if (wl_display_flush(w->connection) < 0) {
        if (errno == EAGAIN) {
            fd->events |= POLLOUT;
        } else {
            wl_display_cancel_read(w->connection);
            w->reading = 0;
            return fail(w, "compositor disconnected during flush");
        }
    }
    return 0;
}

static int wayland_dispatch(ldev_display *d, short revents) {
    wayland *w = d->priv;
    int result = 0;
    if (revents & POLLIN) {
        result = wl_display_read_events(w->connection);
    } else {
        wl_display_cancel_read(w->connection);
    }
    w->reading = 0;
    if (result < 0 || (revents & (POLLERR | POLLHUP | POLLNVAL)) ||
        wl_display_dispatch_pending(w->connection) < 0) {
        fail(w, "compositor disconnected");
    }
    if (w->closed) {
        keyboard_focus(w, 0);
        return -1;
    }
    return 0;
}

static int wayland_commit(ldev_display *d, int y0, int y1) {
    wayland *w = d->priv;
    (void) y0; (void) y1;
    w->dirty = 1;
    return 0;
}

static int wayland_blank(ldev_display *d, int blank) {
    if (blank) {
        ldev_surface_fill(&d->surf, 0);
        wayland_commit(d, 0, d->surf.height - 1);
    }
    return 0; /* Window-local black; power management belongs to the compositor. */
}

static void wayland_input(ldev_display *d, ldev_tracker *tracker, const ldev_keymap *map,
                           int source, int log_raw, const int *enabled) {
    wayland *w = d->priv;
    w->tracker = tracker;
    w->map = map;
    w->source = source;
    w->log_raw = log_raw;
    w->input_enabled = enabled;
}

static void wayland_close(ldev_display *d) {
    wayland *w = d->priv;
    output *o;
    int i;
    if (w) {
        if (w->reading) wl_display_cancel_read(w->connection);
        if (w->initial_sync) wl_callback_destroy(w->initial_sync);
        if (w->frame) wl_callback_destroy(w->frame);
        for (i = 0; i < 2; i++) buffer_destroy(&w->buffers[i]);
        if (w->keyboard) wl_keyboard_destroy(w->keyboard);
        if (w->seat) wl_seat_destroy(w->seat);
#ifdef LDEV_WAYLAND_FRACTIONAL
        if (w->fraction) wp_fractional_scale_v1_destroy(w->fraction);
        if (w->viewport) wp_viewport_destroy(w->viewport);
        if (w->fraction_manager) wp_fractional_scale_manager_v1_destroy(w->fraction_manager);
        if (w->viewporter) wp_viewporter_destroy(w->viewporter);
#endif
        if (w->toplevel) xdg_toplevel_destroy(w->toplevel);
        if (w->xdg_surface) xdg_surface_destroy(w->xdg_surface);
        if (w->surface) wl_surface_destroy(w->surface);
        if (w->shell) xdg_wm_base_destroy(w->shell);
        if (w->shm) wl_shm_destroy(w->shm);
        if (w->compositor) wl_compositor_destroy(w->compositor);
        while ((o = w->outputs) != NULL) {
            w->outputs = o->next;
            wl_output_destroy(o->proxy);
            free(o);
        }
        if (w->registry) wl_registry_destroy(w->registry);
        if (w->connection) wl_display_disconnect(w->connection);
        free(w);
    }
    free(d->surf.mem);
    free(d);
}

ldev_display *ldev_wayland_open(const char *args, const char *app_id, char *err, size_t errlen) {
    ldev_display *d = calloc(1, sizeof(*d));
    wayland *w = calloc(1, sizeof(*w));
    if (strcmp(args, "") != 0 && strcmp(args, "fullscreen") != 0) {
        snprintf(err, errlen, "wayland: expected wayland[:fullscreen]");
        free(d); free(w);
        return NULL;
    }
    if (!d || !w) {
        snprintf(err, errlen, "wayland: out of memory");
        free(d); free(w);
        return NULL;
    }
    d->priv = w;
    w->d = d;
    w->app_id = app_id;
    w->width = d->surf.width = 240;
    w->height = d->surf.height = 320;
    w->scale = 1;
    w->fullscreen = args[0] != '\0';
    w->repeat_key = -1;
    w->repeat_rate = 25; /* Used only with seats older than repeat_info (v4). */
    w->repeat_delay = 600;
    d->surf.stride = 240 * 4;
    d->surf.bpp = 32;
    d->surf.red = (ldev_bitfield) {16, 8};
    d->surf.green = (ldev_bitfield) {8, 8};
    d->surf.blue = (ldev_bitfield) {0, 8};
    d->surf.mem = calloc((size_t) d->surf.stride, d->surf.height);
    w->connection = wl_display_connect(NULL);
    if (!d->surf.mem || !w->connection) goto error;
    w->registry = wl_display_get_registry(w->connection);
    if (!w->registry) goto error;
    wl_registry_add_listener(w->registry, &registry_listener, w);
    w->initial_sync = wl_display_sync(w->connection);
    if (!w->initial_sync) goto error;
    wl_callback_add_listener(w->initial_sync, &initial_listener, w);
    d->kind = "wayland";
    d->commit = wayland_commit;
    d->set_blank = wayland_blank;
    d->set_input = wayland_input;
    d->poll_prepare = wayland_prepare;
    d->poll_dispatch = wayland_dispatch;
    d->next_deadline = wayland_next_deadline;
    d->close = wayland_close;
    return d;
error:
    snprintf(err, errlen, "wayland: cannot connect/allocate (%s); check XDG_RUNTIME_DIR "
             "and WAYLAND_DISPLAY", strerror(errno));
    wayland_close(d);
    return NULL;
}
