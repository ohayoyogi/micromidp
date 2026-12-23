/*
 * Display backends.
 *
 * A backend owns a surface (ldev_surface.h) and whatever it takes to make writes to that
 * surface visible. The presenter in ldev_display.c sits between MIDP and the backend:
 * it scales, keeps the picture across a blank, and is the one place that decides when
 * nothing may be drawn. There is one presenter, so there is one writer to the screen.
 *
 *   fbdev   a Linux framebuffer device (the device path)
 *   sim     an in-memory panel with the device's geometry and pixel format (the PC path)
 *   wayland an xdg-shell window and seat keyboard (optional at build time)
 *
 * Backends are configured from a single spec string, e.g.
 *
 *   fbdev:/dev/graphics/fb0
 *   fbdev:/dev/fb0,update=pan,blank=1
 *   sim:480x854,format=xrgb8888
 *   wayland:fullscreen
 */

#ifndef LDEV_DISPLAY_H
#define LDEV_DISPLAY_H

#include "ldev_surface.h"
#include "ldev_input.h"

#include <poll.h>
#include <stddef.h>
#include <stdint.h>

typedef struct ldev_display ldev_display;

struct ldev_display {
    const char   *kind;
    ldev_surface  surf;
    /* Make rows y0..y1 of the surface visible. NULL = writes are visible as they land. */
    int  (*commit)(ldev_display *d, int y0, int y1);
    /* Turn the panel off (1) or on (0). NULL = not supported, which is not an error. */
    int  (*set_blank)(ldev_display *d, int blank);
    void (*close)(ldev_display *d);
    /* Optional event-loop integration. Every successful prepare must be paired with
     * dispatch, even on timeout/EINTR (revents=0). -1 requests clean process shutdown. */
    int  (*poll_prepare)(ldev_display *d, struct pollfd *fd);
    int  (*poll_dispatch)(ldev_display *d, short revents);
    void (*set_input)(ldev_display *d, ldev_tracker *tracker, const ldev_keymap *map,
                      int source, int log_raw, const int *enabled);
    void *priv;
    /* Optional: when the display needs the loop again without an fd event (key repeat), in
     * ldev_now_ms() time, or -1. NULL = never. */
    long long (*next_deadline)(ldev_display *d);
};

/**
 * Open a backend from its spec.
 *
 * @return NULL with the reason in err when the device cannot be opened or has a layout
 *         this frontend does not write
 */
ldev_display *ldev_display_open(const char *spec, const char *app_id, char *err, size_t errlen);

ldev_display *ldev_fbdev_open(const char *args, char *err, size_t errlen);
ldev_display *ldev_sim_open(const char *args, char *err, size_t errlen);
#ifdef LDEV_WAYLAND
ldev_display *ldev_wayland_open(const char *args, const char *app_id, char *err, size_t errlen);
#endif

/*
 * The presenter.
 */

/** Install d as the screen for a MIDP screen of src_w x src_h. */
int  ldev_presenter_init(ldev_display *d, int src_w, int src_h, ldev_scale_mode mode,
                         char *err, size_t errlen);
void ldev_presenter_shutdown(void);

/** Replace a resizable backend's surface and recompute the shared scaling policy.
 * Caller owns both pixel allocations and frees the old one after success. */
int ldev_presenter_resize(ldev_display *d, const ldev_surface *surface);

/** Matches vkvm_present_fn; installed with vkvm_set_present. */
void ldev_presenter_present(const uint16_t *pixels, int width, int height,
                            int yStart, int yEnd, void *user);

/**
 * Blank or unblank. While blanked, frames are remembered but not drawn; unblanking
 * redraws the whole last frame, because the panel may have lost it.
 */
void ldev_presenter_set_blank(int blank);
int  ldev_presenter_blanked(void);

/**
 * Stop or restart drawing without touching the panel's power.
 *
 * For a host that takes the screen over for a while (a dialog, an incoming call): while
 * held, frames are remembered and nothing is written, so the host's picture stays. Releasing
 * the hold redraws the whole last frame. Independent of blanking; drawing happens only when
 * neither is in force.
 */
void ldev_presenter_set_hold(int hold);
int  ldev_presenter_held(void);

/** Draw the last frame again, borders included. */
void ldev_presenter_redraw(void);

/** Fill the screen with a status colour; used when there is no MIDlet frame to show. */
void ldev_presenter_status(uint16_t rgb565);

/** Write what is currently on the surface to a PPM file. */
int  ldev_presenter_snapshot(const char *path);

/** Frames presented since start, for logs and tests. */
unsigned long ldev_presenter_frames(void);

#endif /* LDEV_DISPLAY_H */
