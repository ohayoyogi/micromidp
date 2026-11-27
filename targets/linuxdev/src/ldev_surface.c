#include "ldev_surface.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/*
 * Widen or narrow an n-bit channel to L bits.
 *
 * Widening repeats the high bits into the low ones, so full scale stays full scale: 5-bit
 * 0x1F becomes 8-bit 0xFF, not 0xF8. present_fb.c records why -- white otherwise comes
 * out grey.
 */
static unsigned rescale(unsigned v, unsigned n, unsigned L) {
    unsigned out = 0;
    int have = 0;

    if (L == 0 || n == 0) {
        return 0;
    }
    if (L <= n) {
        return v >> (n - L);
    }
    while (have < (int) L) {
        int shift = (int) L - have - (int) n;
        out |= shift >= 0 ? v << shift : v >> -shift;
        have += (int) n;
    }
    return out & ((1u << L) - 1u);
}

static int field_ok(const ldev_bitfield *f, int bpp, int optional) {
    if (f->length == 0) {
        return optional;
    }
    return f->length <= 8 && f->offset + f->length <= (unsigned) bpp;
}

int ldev_surface_check(const ldev_surface *s, char *why, size_t whylen) {
    if (s->bpp != 16 && s->bpp != 24 && s->bpp != 32) {
        snprintf(why, whylen, "unsupported depth %d bpp (need 16, 24 or 32)", s->bpp);
        return -1;
    }
    if (s->width <= 0 || s->height <= 0) {
        snprintf(why, whylen, "empty surface %dx%d", s->width, s->height);
        return -1;
    }
    if (s->stride < s->width * (s->bpp / 8)) {
        snprintf(why, whylen, "stride %d is less than %d pixels of %d bpp",
                 s->stride, s->width, s->bpp);
        return -1;
    }
    if (!field_ok(&s->red, s->bpp, 0) || !field_ok(&s->green, s->bpp, 0) ||
        !field_ok(&s->blue, s->bpp, 0) || !field_ok(&s->transp, s->bpp, 1)) {
        snprintf(why, whylen,
                 "unsupported colour fields r%u@%u g%u@%u b%u@%u a%u@%u in %d bpp",
                 s->red.length, s->red.offset, s->green.length, s->green.offset,
                 s->blue.length, s->blue.offset, s->transp.length, s->transp.offset,
                 s->bpp);
        return -1;
    }
    return 0;
}

uint32_t ldev_surface_encode(const ldev_surface *s, uint16_t p) {
    unsigned r = (p >> 11) & 0x1F;
    unsigned g = (p >> 5)  & 0x3F;
    unsigned b =  p        & 0x1F;
    uint32_t v;

    v  = (uint32_t) rescale(r, 5, s->red.length)   << s->red.offset;
    v |= (uint32_t) rescale(g, 6, s->green.length) << s->green.offset;
    v |= (uint32_t) rescale(b, 5, s->blue.length)  << s->blue.offset;
    /*
     * Opaque, explicitly. Some display controllers blend the framebuffer by its alpha, and
     * a zero there turns a correct picture into nothing at all.
     */
    if (s->transp.length > 0) {
        v |= ((1u << s->transp.length) - 1u) << s->transp.offset;
    }
    return v;
}

static uint32_t load_px(const unsigned char *px, int bpp) {
    switch (bpp) {
    case 16: return (uint32_t) px[0] | ((uint32_t) px[1] << 8);
    case 24: return (uint32_t) px[0] | ((uint32_t) px[1] << 8) | ((uint32_t) px[2] << 16);
    default: return (uint32_t) px[0] | ((uint32_t) px[1] << 8) |
                    ((uint32_t) px[2] << 16) | ((uint32_t) px[3] << 24);
    }
}

static void store_px(unsigned char *px, int bpp, uint32_t v) {
    px[0] = (unsigned char) v;
    px[1] = (unsigned char) (v >> 8);
    if (bpp >= 24) {
        px[2] = (unsigned char) (v >> 16);
    }
    if (bpp == 32) {
        px[3] = (unsigned char) (v >> 24);
    }
}

static unsigned field_get(uint32_t v, const ldev_bitfield *f) {
    if (f->length == 0) {
        return 0;
    }
    return (v >> f->offset) & ((1u << f->length) - 1u);
}

void ldev_surface_decode(const ldev_surface *s, const unsigned char *px,
                         unsigned char *r, unsigned char *g, unsigned char *b) {
    uint32_t v = load_px(px, s->bpp);

    *r = (unsigned char) rescale(field_get(v, &s->red),   s->red.length,   8);
    *g = (unsigned char) rescale(field_get(v, &s->green), s->green.length, 8);
    *b = (unsigned char) rescale(field_get(v, &s->blue),  s->blue.length,  8);
}

int ldev_layout_compute(ldev_layout *l, const ldev_surface *s,
                        int src_w, int src_h, ldev_scale_mode mode) {
    int x;

    memset(l, 0, sizeof(*l));
    if (src_w <= 0 || src_h <= 0) {
        return -1;
    }
    l->src_w = src_w;
    l->src_h = src_h;

    switch (mode) {
    case LDEV_SCALE_NONE:
        if (src_w > s->width || src_h > s->height) {
            return -1;
        }
        l->dst_w = src_w;
        l->dst_h = src_h;
        break;
    case LDEV_SCALE_FIT:
        /* Compare the two candidate factors without floating point: w/src_w vs h/src_h. */
        if ((long) s->width * src_h <= (long) s->height * src_w) {
            l->dst_w = s->width;
            l->dst_h = (int) ((long) src_h * s->width / src_w);
        } else {
            l->dst_h = s->height;
            l->dst_w = (int) ((long) src_w * s->height / src_h);
        }
        break;
    case LDEV_SCALE_INTEGER:
    default: {
        if (mode > LDEV_SCALE_FIXED) {
            long c = (long) mode - LDEV_SCALE_FIXED;
            l->dst_w = (int) (src_w * c / 100);
            l->dst_h = (int) (src_h * c / 100);
            if (l->dst_w > s->width || l->dst_h > s->height) {
                return ldev_layout_compute(l, s, src_w, src_h, LDEV_SCALE_FIT);
            }
            break;
        }
        int f = s->width / src_w;
        if (s->height / src_h < f) {
            f = s->height / src_h;
        }
        if (f < 1) {
            /* Smaller than the source: integer scaling cannot help, shrink to fit. */
            return ldev_layout_compute(l, s, src_w, src_h, LDEV_SCALE_FIT);
        }
        l->dst_w = src_w * f;
        l->dst_h = src_h * f;
        break;
    }
    }
    if (l->dst_w <= 0 || l->dst_h <= 0) {
        return -1;
    }
    l->dst_x = (s->width  - l->dst_w) / 2;
    l->dst_y = (s->height - l->dst_h) / 2;

    l->col_map = (int *) malloc(sizeof(int) * (size_t) l->dst_w);
    if (l->col_map == NULL) {
        return -1;
    }
    for (x = 0; x < l->dst_w; x++) {
        l->col_map[x] = (int) ((long) x * src_w / l->dst_w);
    }
    return 0;
}

void ldev_layout_free(ldev_layout *l) {
    free(l->col_map);
    l->col_map = NULL;
}

void ldev_surface_fill(const ldev_surface *s, uint16_t rgb565) {
    uint32_t v = ldev_surface_encode(s, rgb565);
    int bytes = s->bpp / 8;
    int x, y;

    for (y = 0; y < s->height; y++) {
        unsigned char *row = s->mem + (size_t) y * (size_t) s->stride;
        for (x = 0; x < s->width; x++) {
            store_px(row + (size_t) x * (size_t) bytes, s->bpp, v);
        }
    }
}

void ldev_blit_rgb565(const ldev_surface *s, const ldev_layout *l,
                      const uint16_t *src, int src_stride_bytes, int y0, int y1,
                      int *out_y0, int *out_y1) {
    int bytes = s->bpp / 8;
    int dy0, dy1, dy;

    *out_y0 = *out_y1 = -1;
    if (y0 < 0) {
        y0 = 0;
    }
    if (y1 >= l->src_h) {
        y1 = l->src_h - 1;
    }
    if (y0 > y1 || l->col_map == NULL) {
        return;
    }

    /*
     * Output row dy shows source row dy * src_h / dst_h. The rows showing y0..y1 are
     * therefore ceil(y0 * dst_h / src_h) up to ceil((y1 + 1) * dst_h / src_h) - 1.
     */
    dy0 = (int) (((long) y0 * l->dst_h + l->src_h - 1) / l->src_h);
    dy1 = (int) (((long) (y1 + 1) * l->dst_h + l->src_h - 1) / l->src_h) - 1;
    if (dy1 >= l->dst_h) {
        dy1 = l->dst_h - 1;
    }

    /*
     * The usual Wayland and framebuffer format: 32 bpp, 8-bit channels, little-endian.
     * Widen 5/6-bit channels with shifts (the same result as rescale()) and store whole
     * words instead of going through the generic per-byte path.
     */
    int fast32 = s->bpp == 32 && s->red.length == 8 && s->green.length == 8 &&
                 s->blue.length == 8 && (s->transp.length == 0 || s->transp.length == 8) &&
                 ((uintptr_t) s->mem & 3u) == 0 && (s->stride & 3) == 0 &&
                 __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__;
    uint32_t alpha = s->transp.length ? 0xFFu << s->transp.offset : 0;
    const unsigned char *prev = NULL;
    int prev_sy = -1;

    for (dy = dy0; dy <= dy1; dy++) {
        int sy = (int) ((long) dy * l->src_h / l->dst_h);
        const uint16_t *srow =
            (const uint16_t *) ((const unsigned char *) src + (size_t) sy * src_stride_bytes);
        unsigned char *drow = s->mem + (size_t) (l->dst_y + dy) * (size_t) s->stride +
                              (size_t) l->dst_x * (size_t) bytes;
        int x;

        /* Scaling up repeats source rows: copy the row just written instead of redoing it. */
        if (sy == prev_sy) {
            memcpy(drow, prev, (size_t) l->dst_w * (size_t) bytes);
            continue;
        }
        prev = drow;
        prev_sy = sy;

        /*
         * Neighbouring output columns usually repeat a source pixel; converting once per
         * run rather than once per output pixel is the cheap part of being fast here.
         */
        int last = -1;
        uint32_t v = 0;
        if (fast32) {
            uint32_t *out = (uint32_t *) (void *) drow;
            for (x = 0; x < l->dst_w; x++) {
                int sx = l->col_map[x];
                if (sx != last) {
                    unsigned p = srow[sx];
                    unsigned r = (p >> 11) & 0x1F, g = (p >> 5) & 0x3F, b = p & 0x1F;
                    v = ((uint32_t) ((r << 3) | (r >> 2)) << s->red.offset) |
                        ((uint32_t) ((g << 2) | (g >> 4)) << s->green.offset) |
                        ((uint32_t) ((b << 3) | (b >> 2)) << s->blue.offset) | alpha;
                    last = sx;
                }
                out[x] = v;
            }
            continue;
        }
        for (x = 0; x < l->dst_w; x++) {
            int sx = l->col_map[x];
            if (sx != last) {
                v = ldev_surface_encode(s, srow[sx]);
                last = sx;
            }
            store_px(drow + (size_t) x * (size_t) bytes, s->bpp, v);
        }
    }
    if (dy0 <= dy1) {
        *out_y0 = l->dst_y + dy0;
        *out_y1 = l->dst_y + dy1;
    }
}

int ldev_surface_write_ppm(const ldev_surface *s, const char *path) {
    FILE *f = fopen(path, "wb");
    int bytes = s->bpp / 8;
    int x, y;
    int ok;

    if (f == NULL) {
        return -1;
    }
    fprintf(f, "P6\n%d %d\n255\n", s->width, s->height);
    for (y = 0; y < s->height; y++) {
        const unsigned char *row = s->mem + (size_t) y * (size_t) s->stride;
        for (x = 0; x < s->width; x++) {
            unsigned char rgb[3];
            ldev_surface_decode(s, row + (size_t) x * (size_t) bytes, &rgb[0], &rgb[1], &rgb[2]);
            fwrite(rgb, 1, 3, f);
        }
    }
    ok = !ferror(f);
    if (fclose(f) != 0) {
        ok = 0;
    }
    return ok ? 0 : -1;
}
