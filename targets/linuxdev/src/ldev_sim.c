/*
 * The simulated panel: a surface in memory with a device's geometry and pixel format.
 *
 *   sim[:<W>x<H>][,format=<fmt>][,stride=<bytes>]
 *
 *   fmt   rgb565     16 bpp, R5 G6 B5
 *         xrgb8888   32 bpp, B in the first byte (most desktop framebuffers)
 *         argb8888   the same with alpha in the top byte
 *         abgr8888   32 bpp, R in the first byte (Android's RGBA_8888 in memory)
 *         rgb888     24 bpp, B in the first byte
 *
 * The defaults, 480x854 xrgb8888, are the KYF31 panel size from the public device tree
 * with a guessed format. Neither is a measurement, which is exactly why they are options:
 * once the device's fbdev log is known, the same values go here and the PC run draws
 * through the same conversion and scaling code as the device will.
 *
 * stride= pads every row, to exercise the code paths a padded framebuffer takes.
 * What is on the panel is read with the `snap` command (a PPM file).
 */

#include "ldev_display.h"
#include "ldev_log.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* A panel that is off shows nothing; clearing it lets a snapshot show that it was. */
static int sim_set_blank(ldev_display *d, int blank) {
    if (blank) {
        memset(d->surf.mem, 0, (size_t) d->surf.stride * (size_t) d->surf.height);
    }
    return 0;
}

static void sim_close(ldev_display *d) {
    free(d->priv);
    free(d);
}

static void set_field(ldev_bitfield *f, unsigned offset, unsigned length) {
    f->offset = offset;
    f->length = length;
}

ldev_display *ldev_sim_open(const char *args, char *err, size_t errlen) {
    ldev_display *d;
    char geom[32] = "480x854", fmt[32] = "xrgb8888", val[32], why[160];
    int w, h;

    ldev_opt(args, NULL, geom, sizeof(geom));
    ldev_opt(args, "format", fmt, sizeof(fmt));
    if (sscanf(geom, "%dx%d", &w, &h) != 2 || w <= 0 || h <= 0 || w > 8192 || h > 8192) {
        snprintf(err, errlen, "sim: bad geometry '%s' (expected WxH)", geom);
        return NULL;
    }

    d = (ldev_display *) calloc(1, sizeof(*d));
    if (d == NULL) {
        snprintf(err, errlen, "out of memory");
        return NULL;
    }
    d->kind = "sim";
    d->close = sim_close;
    d->set_blank = sim_set_blank;
    d->surf.width = w;
    d->surf.height = h;

    if (strcmp(fmt, "rgb565") == 0) {
        d->surf.bpp = 16;
        set_field(&d->surf.red, 11, 5);
        set_field(&d->surf.green, 5, 6);
        set_field(&d->surf.blue, 0, 5);
    } else if (strcmp(fmt, "xrgb8888") == 0 || strcmp(fmt, "argb8888") == 0) {
        d->surf.bpp = 32;
        set_field(&d->surf.red, 16, 8);
        set_field(&d->surf.green, 8, 8);
        set_field(&d->surf.blue, 0, 8);
        if (fmt[0] == 'a') {
            set_field(&d->surf.transp, 24, 8);
        }
    } else if (strcmp(fmt, "abgr8888") == 0) {
        d->surf.bpp = 32;
        set_field(&d->surf.red, 0, 8);
        set_field(&d->surf.green, 8, 8);
        set_field(&d->surf.blue, 16, 8);
        set_field(&d->surf.transp, 24, 8);
    } else if (strcmp(fmt, "rgb888") == 0) {
        d->surf.bpp = 24;
        set_field(&d->surf.red, 16, 8);
        set_field(&d->surf.green, 8, 8);
        set_field(&d->surf.blue, 0, 8);
    } else {
        snprintf(err, errlen, "sim: unknown format '%s'", fmt);
        free(d);
        return NULL;
    }

    d->surf.stride = w * (d->surf.bpp / 8);
    if (ldev_opt(args, "stride", val, sizeof(val))) {
        d->surf.stride = atoi(val);
    }
    if (ldev_surface_check(&d->surf, why, sizeof(why)) != 0) {
        snprintf(err, errlen, "sim: %s", why);
        free(d);
        return NULL;
    }
    d->priv = calloc((size_t) d->surf.stride, (size_t) h);
    if (d->priv == NULL) {
        snprintf(err, errlen, "out of memory");
        free(d);
        return NULL;
    }
    d->surf.mem = (unsigned char *) d->priv;
    return d;
}
