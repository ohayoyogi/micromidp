/*
 * The fbdev backend.
 *
 *   fbdev[:<path>][,update=none|pan][,blank=0|1]
 *
 * Without a path, /dev/fb0 and then /dev/graphics/fb0 (Android's location) are tried.
 *
 * Everything about the layout is read from the device and logged, and a layout that
 * ldev_surface_check rejects is a hard failure. Whether a write to the mapping is enough
 * to change the picture, or the driver also wants FBIOPAN_DISPLAY (update=pan) or a
 * vendor-specific commit, depends on the driver and has to be found on the device; the
 * option is here so that finding it does not need a rebuild. A vendor ioctl, if one turns
 * out to be needed, belongs in this file as another update= value.
 *
 * This is not javacall/implementation/common/present_fb.c. That one is the port's
 * built-in desktop sink and assumes XRGB8888 when the depth is 32; this one does not
 * assume anything, scales, and can blank.
 */

#include "ldev_display.h"
#include "ldev_log.h"

#include <errno.h>
#include <fcntl.h>
#include <linux/fb.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

typedef struct {
    int    fd;
    void  *map;
    size_t map_len;
    int    pan;
    int    use_blank;
    struct fb_var_screeninfo var;
} fbdev_priv;

static int fb_commit(ldev_display *d, int y0, int y1) {
    fbdev_priv *p = (fbdev_priv *) d->priv;

    (void) y0; (void) y1;
    if (!p->pan) {
        return 0;
    }
    return ioctl(p->fd, FBIOPAN_DISPLAY, &p->var) == 0 ? 0 : -1;
}

static int fb_set_blank(ldev_display *d, int blank) {
    fbdev_priv *p = (fbdev_priv *) d->priv;

    if (!p->use_blank) {
        return 0;
    }
    if (ioctl(p->fd, FBIOBLANK, blank ? FB_BLANK_POWERDOWN : FB_BLANK_UNBLANK) != 0) {
        ldev_log("fbdev: FBIOBLANK %d: %s\n", blank, strerror(errno));
        return -1;
    }
    return 0;
}

static void fb_close(ldev_display *d) {
    fbdev_priv *p = (fbdev_priv *) d->priv;

    if (p->map != NULL && p->map != MAP_FAILED) {
        munmap(p->map, p->map_len);
    }
    if (p->fd >= 0) {
        close(p->fd);
    }
    free(p);
    free(d);
}

static void copy_field(ldev_bitfield *dst, const struct fb_bitfield *src) {
    dst->offset = src->offset;
    dst->length = src->length;
}

ldev_display *ldev_fbdev_open(const char *args, char *err, size_t errlen) {
    static const char *const defaults[] = { "/dev/fb0", "/dev/graphics/fb0" };
    struct fb_fix_screeninfo fix;
    ldev_display *d;
    fbdev_priv   *p;
    char path[256], val[32], why[160];
    size_t visible_off, need;
    unsigned i;

    d = (ldev_display *) calloc(1, sizeof(*d));
    p = (fbdev_priv *) calloc(1, sizeof(*p));
    if (d == NULL || p == NULL) {
        free(d);
        free(p);
        snprintf(err, errlen, "out of memory");
        return NULL;
    }
    p->fd = -1;
    p->use_blank = 1;
    d->kind = "fbdev";
    d->priv = p;
    d->commit = fb_commit;
    d->set_blank = fb_set_blank;
    d->close = fb_close;

    if (ldev_opt(args, "update", val, sizeof(val))) {
        if (strcmp(val, "pan") == 0) {
            p->pan = 1;
        } else if (strcmp(val, "none") != 0) {
            snprintf(err, errlen, "fbdev: update must be none or pan, not '%s'", val);
            fb_close(d);
            return NULL;
        }
    }
    if (ldev_opt(args, "blank", val, sizeof(val))) {
        p->use_blank = atoi(val) != 0;
    }

    if (ldev_opt(args, NULL, path, sizeof(path))) {
        p->fd = open(path, O_RDWR);
        if (p->fd < 0) {
            snprintf(err, errlen, "fbdev: %s: %s", path, strerror(errno));
            fb_close(d);
            return NULL;
        }
    } else {
        for (i = 0; i < sizeof(defaults) / sizeof(defaults[0]) && p->fd < 0; i++) {
            snprintf(path, sizeof(path), "%s", defaults[i]);
            p->fd = open(path, O_RDWR);
        }
        if (p->fd < 0) {
            snprintf(err, errlen, "fbdev: neither /dev/fb0 nor /dev/graphics/fb0 opened: %s",
                     strerror(errno));
            fb_close(d);
            return NULL;
        }
    }

    if (ioctl(p->fd, FBIOGET_VSCREENINFO, &p->var) != 0 ||
        ioctl(p->fd, FBIOGET_FSCREENINFO, &fix) != 0) {
        snprintf(err, errlen, "fbdev: %s: screeninfo ioctl failed: %s", path, strerror(errno));
        fb_close(d);
        return NULL;
    }

    /* Logged in full before any check, so a rejected device still reports what it is. */
    ldev_log("fbdev: %s id '%.16s' type %u visual %u\n", path, fix.id, fix.type, fix.visual);
    ldev_log("fbdev: res %ux%u virtual %ux%u offset %u,%u bpp %u line_length %u smem_len %u\n",
             p->var.xres, p->var.yres, p->var.xres_virtual, p->var.yres_virtual,
             p->var.xoffset, p->var.yoffset, p->var.bits_per_pixel,
             fix.line_length, fix.smem_len);
    ldev_log("fbdev: red %u@%u green %u@%u blue %u@%u transp %u@%u grayscale %u nonstd %u\n",
             p->var.red.length, p->var.red.offset, p->var.green.length, p->var.green.offset,
             p->var.blue.length, p->var.blue.offset, p->var.transp.length,
             p->var.transp.offset, p->var.grayscale, p->var.nonstd);

    if (fix.type != FB_TYPE_PACKED_PIXELS ||
        (fix.visual != FB_VISUAL_TRUECOLOR && fix.visual != FB_VISUAL_DIRECTCOLOR)) {
        snprintf(err, errlen, "fbdev: %s is not a packed true-colour framebuffer "
                 "(type %u visual %u)", path, fix.type, fix.visual);
        fb_close(d);
        return NULL;
    }
    if (p->var.grayscale != 0 || p->var.nonstd != 0 ||
        p->var.red.msb_right || p->var.green.msb_right || p->var.blue.msb_right) {
        snprintf(err, errlen, "fbdev: %s uses a non-standard pixel layout "
                 "(grayscale %u nonstd %u)", path, p->var.grayscale, p->var.nonstd);
        fb_close(d);
        return NULL;
    }

    d->surf.width  = (int) p->var.xres;
    d->surf.height = (int) p->var.yres;
    d->surf.bpp    = (int) p->var.bits_per_pixel;
    d->surf.stride = (int) fix.line_length;
    copy_field(&d->surf.red,    &p->var.red);
    copy_field(&d->surf.green,  &p->var.green);
    copy_field(&d->surf.blue,   &p->var.blue);
    copy_field(&d->surf.transp, &p->var.transp);
    if (ldev_surface_check(&d->surf, why, sizeof(why)) != 0) {
        snprintf(err, errlen, "fbdev: %s: %s", path, why);
        fb_close(d);
        return NULL;
    }

    visible_off = (size_t) p->var.yoffset * fix.line_length +
                  (size_t) p->var.xoffset * (p->var.bits_per_pixel / 8);
    need = visible_off + (size_t) fix.line_length * p->var.yres;
    p->map_len = fix.smem_len != 0 ? fix.smem_len
                                   : (size_t) fix.line_length * p->var.yres_virtual;
    if (need > p->map_len) {
        snprintf(err, errlen, "fbdev: %s: visible area ends at %zu, past the %zu-byte "
                 "buffer", path, need, p->map_len);
        fb_close(d);
        return NULL;
    }
    p->map = mmap(NULL, p->map_len, PROT_READ | PROT_WRITE, MAP_SHARED, p->fd, 0);
    if (p->map == MAP_FAILED) {
        snprintf(err, errlen, "fbdev: %s: mmap %zu bytes: %s", path, p->map_len,
                 strerror(errno));
        fb_close(d);
        return NULL;
    }
    d->surf.mem = (unsigned char *) p->map + visible_off;
    ldev_log("fbdev: update=%s blank=%d\n", p->pan ? "pan" : "none", p->use_blank);
    return d;
}
