/*
 * A destination surface, and how an RGB565 MIDP screen is put on it.
 *
 * MIDP renders RGB565 into a buffer the port owns (vkvm_video.h). A display backend only
 * has to say where its pixels are and how they are laid out; this file does the rest --
 * colour conversion, aspect-preserving nearest-neighbour scaling and the borders around
 * it -- so the fbdev backend and the simulated panel share one tested implementation.
 *
 * THE LAYOUT IS DESCRIBED, NOT GUESSED. The colour fields come from the framebuffer's own
 * fb_var_screeninfo bitfields, the row pitch from fb_fix_screeninfo.line_length. A panel
 * driver's "bpp=24" says how the panel is wired, not how the framebuffer stores a pixel,
 * and it is the second that matters here. A layout this file cannot write is rejected by
 * ldev_surface_check with a reason, instead of being written in some best guess.
 *
 * Pixels are stored little-endian, as on every ARMv7 Linux this targets; big-endian
 * framebuffers are rejected by the caller rather than handled.
 */

#ifndef LDEV_SURFACE_H
#define LDEV_SURFACE_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
    unsigned offset;    /* bit position of the least significant bit */
    unsigned length;    /* 0 = the channel does not exist (only valid for transp) */
} ldev_bitfield;

typedef struct {
    unsigned char *mem;         /* top-left visible pixel */
    int            width, height;
    int            stride;      /* bytes per row, >= width * bpp / 8 */
    int            bpp;         /* 16, 24 or 32 */
    ldev_bitfield  red, green, blue, transp;
} ldev_surface;

typedef enum {
    LDEV_SCALE_INTEGER = 0,     /* largest whole factor that fits; crisp, may leave borders */
    LDEV_SCALE_FIT,             /* largest factor that fits, aspect kept */
    LDEV_SCALE_NONE,            /* 1:1, centred */
    /* A fixed factor in hundredths, LDEV_SCALE_FIXED + 200 for 2x: output pixels per MIDP
     * pixel, centred; shrinks to fit (like INTEGER) when the result does not fit. */
    LDEV_SCALE_FIXED = 1000
} ldev_scale_mode;

/* Where the MIDP screen lands on the surface, and the precomputed column map. */
typedef struct {
    int src_w, src_h;
    int dst_x, dst_y, dst_w, dst_h;
    int *col_map;               /* dst_w entries: source column for each output column */
} ldev_layout;

/**
 * @return 0 if the layout can be written; -1 with the reason in why otherwise
 */
int ldev_surface_check(const ldev_surface *s, char *why, size_t whylen);

/** Encode one RGB565 pixel in the surface's format. Transparency is set opaque. */
uint32_t ldev_surface_encode(const ldev_surface *s, uint16_t rgb565);

/** Decode a surface pixel to 8-bit R, G, B, for snapshots and tests. */
void ldev_surface_decode(const ldev_surface *s, const unsigned char *px,
                         unsigned char *r, unsigned char *g, unsigned char *b);

/**
 * Work out the placement. Frees nothing; call ldev_layout_free when replacing one.
 *
 * @return 0, or -1 if the source is empty, the surface is smaller than the source in
 *         LDEV_SCALE_NONE, or allocation failed
 */
int  ldev_layout_compute(ldev_layout *l, const ldev_surface *s,
                         int src_w, int src_h, ldev_scale_mode mode);
void ldev_layout_free(ldev_layout *l);

/** Fill the whole surface with one RGB565 colour (the borders, or a status colour). */
void ldev_surface_fill(const ldev_surface *s, uint16_t rgb565);

/**
 * Scale and convert source rows y0..y1 (inclusive) onto the surface.
 *
 * Writes every output row any of those source rows maps to, and nothing else, so a
 * partial MIDP flush costs a partial blit.
 *
 * @return the first and last output rows written, through out_y0/out_y1 (both -1 if none)
 */
void ldev_blit_rgb565(const ldev_surface *s, const ldev_layout *l,
                      const uint16_t *src, int src_stride_bytes, int y0, int y1,
                      int *out_y0, int *out_y1);

/**
 * Write the surface as a binary PPM (P6).
 *
 * @return 0 on success
 */
int ldev_surface_write_ppm(const ldev_surface *s, const char *path);

#endif /* LDEV_SURFACE_H */
