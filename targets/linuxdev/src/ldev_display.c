#include "ldev_display.h"
#include "ldev_log.h"

#include <stdio.h>
#include <string.h>

ldev_display *ldev_display_open(const char *spec, const char *app_id, char *err, size_t errlen) {
    const char *colon = strchr(spec, ':');
    size_t kind_len = colon ? (size_t) (colon - spec) : strlen(spec);
    const char *args = colon ? colon + 1 : "";

    if (kind_len == 5 && strncmp(spec, "fbdev", 5) == 0) {
        return ldev_fbdev_open(args, err, errlen);
    }
    if (kind_len == 3 && strncmp(spec, "sim", 3) == 0) {
        return ldev_sim_open(args, err, errlen);
    }
    if (kind_len == 7 && strncmp(spec, "wayland", 7) == 0) {
#ifdef LDEV_WAYLAND
        return ldev_wayland_open(args, app_id, err, errlen);
#else
        snprintf(err, errlen, "Wayland support was disabled at build time (see WAYLAND=1)");
        return NULL;
#endif
    }
    snprintf(err, errlen, "unknown display '%.*s' (expected fbdev, sim or wayland)",
             (int) kind_len, spec);
    return NULL;
}

/* ------------------------------------------------------------------- presenter */

static ldev_display   *disp;
static ldev_layout     layout;
static int             blanked;
static int             held;            /* drawing stopped by the host; panel left as is */
static const uint16_t *last_pixels;     /* MIDP's buffer; it outlives every present */
static int             last_w, last_h;
static unsigned long   frames;
static int             status_shown;    /* the surface holds a status fill, borders too */
static uint16_t        status_colour;
static ldev_scale_mode scale_mode;

static void commit(int y0, int y1) {
    if (disp->commit != NULL && y0 >= 0) {
        if (disp->commit(disp, y0, y1) != 0) {
            ldev_log("display: commit of rows %d-%d failed\n", y0, y1);
        }
    }
}

int ldev_presenter_init(ldev_display *d, int src_w, int src_h, ldev_scale_mode mode,
                        char *err, size_t errlen) {
    disp = d;
    scale_mode = mode;
    blanked = held = status_shown = 0;
    last_pixels = NULL;
    if (ldev_layout_compute(&layout, &d->surf, src_w, src_h, mode) != 0) {
        snprintf(err, errlen, "cannot place a %dx%d screen on a %dx%d display",
                 src_w, src_h, d->surf.width, d->surf.height);
        return -1;
    }
    ldev_log("display: %s %dx%d %dbpp stride %d; MIDP %dx%d drawn at %d,%d size %dx%d\n",
             d->kind, d->surf.width, d->surf.height, d->surf.bpp, d->surf.stride,
             src_w, src_h, layout.dst_x, layout.dst_y, layout.dst_w, layout.dst_h);
    ldev_surface_fill(&d->surf, 0);
    commit(0, d->surf.height - 1);
    return 0;
}

void ldev_presenter_shutdown(void) {
    ldev_layout_free(&layout);
    disp = NULL;
    last_pixels = NULL;
}

int ldev_presenter_resize(ldev_display *d, const ldev_surface *surface) {
    ldev_layout next;

    if (disp != d || ldev_layout_compute(&next, surface, layout.src_w, layout.src_h,
                                        scale_mode) != 0) {
        return -1;
    }
    ldev_layout_free(&layout);
    layout = next;
    d->surf = *surface;
    if (status_shown && !blanked && !held) {
        ldev_surface_fill(&d->surf, status_colour);
        commit(0, d->surf.height - 1);
    } else {
        ldev_presenter_redraw();
    }
    return 0;
}

void ldev_presenter_present(const uint16_t *pixels, int width, int height,
                            int yStart, int yEnd, void *user) {
    int oy0, oy1;

    (void) user;
    if (disp == NULL || pixels == NULL) {
        return;
    }
    if (width != layout.src_w || height != layout.src_h) {
        /* The screen size is fixed at lcd init; a different one means a setup bug. */
        ldev_log("display: frame %dx%d does not match the configured %dx%d; dropped\n",
                 width, height, layout.src_w, layout.src_h);
        return;
    }
    last_pixels = pixels;
    last_w = width;
    last_h = height;
    frames++;
    if (blanked || held) {
        return;
    }
    if (status_shown) {
        /* The first frame after a status colour: the borders still show that colour. */
        status_shown = 0;
        ldev_presenter_redraw();
        return;
    }
    ldev_blit_rgb565(&disp->surf, &layout, pixels, width * 2, yStart, yEnd, &oy0, &oy1);
    commit(oy0, oy1);
}

void ldev_presenter_redraw(void) {
    int oy0, oy1;

    if (disp == NULL || blanked || held) {
        return;
    }
    ldev_surface_fill(&disp->surf, 0);
    if (last_pixels != NULL) {
        ldev_blit_rgb565(&disp->surf, &layout, last_pixels, last_w * 2, 0, last_h - 1,
                         &oy0, &oy1);
    }
    commit(0, disp->surf.height - 1);
}

void ldev_presenter_set_blank(int blank) {
    if (disp == NULL || blank == blanked) {
        return;
    }
    blanked = blank;
    if (disp->set_blank != NULL && disp->set_blank(disp, blank) != 0) {
        ldev_log("display: %s failed\n", blank ? "blank" : "unblank");
    }
    if (!blank) {
        ldev_presenter_redraw();
    }
}

int ldev_presenter_blanked(void) {
    return blanked;
}

void ldev_presenter_set_hold(int hold) {
    if (disp == NULL || hold == held) {
        return;
    }
    held = hold;
    if (!hold) {
        ldev_presenter_redraw();
    }
}

int ldev_presenter_held(void) {
    return held;
}

void ldev_presenter_status(uint16_t rgb565) {
    if (disp == NULL) {
        return;
    }
    last_pixels = NULL;
    status_shown = 1;
    status_colour = rgb565;
    if (blanked || held) {
        return;
    }
    ldev_surface_fill(&disp->surf, rgb565);
    commit(0, disp->surf.height - 1);
}

int ldev_presenter_snapshot(const char *path) {
    if (disp == NULL) {
        return -1;
    }
    return ldev_surface_write_ppm(&disp->surf, path);
}

unsigned long ldev_presenter_frames(void) {
    return frames;
}
