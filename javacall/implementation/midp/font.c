/*
 * RGB565 text compositor for legacy glyph callbacks and native bitmap profiles.
 *
 * With no source installed, decline so MIDP retains its built-in Latin font.
 * The legacy source API serves Unifont and Vita coverage glyphs at their own
 * metrics. The bitmap backend resolves each size query independently; only
 * set_font changes the descriptor used by the following draw. Measurement never
 * rasterizes a glyph or changes this draw state.
 *
 * Coordinates passed to draw are the top of the line: MIDP has already applied
 * BASELINE/BOTTOM and horizontal anchors. Bitmap style synthesis reserves its
 * full overhang in both the reported advance and the clipped drawing bounds.
 */

#include <javacall_font.h>

#include "vkvm_font.h"
#include "vkvm_font_bitmap.h"
#include "font_ascii_data.h"

/* The built-in ASCII font's cell, and the fallback when no source has been measured.
 * The live numbers come from vkvm_font_metrics(), because the Vita's system font needs a
 * taller cell than this one -- see vkvm_font.h. */
#define FONT_HEIGHT  16
#define FONT_ASCENT  14
#define FONT_DESCENT 2
#define FONT_LEADING 0

static vkvm_glyph_fn glyph_fn;
static void         *glyph_user;
static const vkvm_font_bitmap_profile *draw_profile;
static javacall_font_style draw_style;
static unsigned char draw_scratch[256];

int javacall_font_resolve_size(int requested, int free_size, int *rounded) {
    int nominal = requested;
    const vkvm_font_bitmap_profile *p;
    if (!vkvm_font_japanese_enabled()) {
        if (!free_size) {
            if (requested == 8) { if (rounded) *rounded = 8; return 8; }
            if (requested == 16) { if (rounded) *rounded = 16; return 16; }
            if (rounded) *rounded = 0;
            return 12;
        }
        if (rounded) *rounded = nominal <= JAVACALL_FONT_SIZE_SMALL ? 8 :
                                nominal >= JAVACALL_FONT_SIZE_LARGE ? 16 : 0;
        return nominal;
    }
    if (!free_size) {
        const vkvm_font_bitmap_pack *pack = vkvm_font_bitmap_installed();
        size_t slot = (requested == 8) ? 0 : (requested == 16 ? 2 : 1);
        if (pack && slot < pack->profile_count) {
            if (rounded) *rounded = requested;
            return pack->profiles[slot].native_size;
        }
    }
    p = vkvm_font_bitmap_resolve(nominal, NULL);
    if (p && rounded) {
        const vkvm_font_bitmap_pack *pack = vkvm_font_bitmap_installed();
        size_t i = (size_t)(p - pack->profiles);
        *rounded = (i == 0) ? 8 : (i == 2 ? 16 : 0);
    }
    return p ? p->native_size : nominal;
}

void vkvm_set_glyph_source(vkvm_glyph_fn fn, void *user) {
    vkvm_font_install_bitmap(NULL);
    draw_profile = NULL;
    glyph_fn   = fn;
    glyph_user = user;
}

int vkvm_have_glyph_source(void) {
    return glyph_fn != NULL;
}

javacall_result javacall_font_set_font(javacall_font_face face,
                                       javacall_font_style style,
                                       javacall_font_size size) {
    (void) face;
    draw_style = style;
    draw_profile = vkvm_font_bitmap_find(size);

    /* The whole design hinges on this returning FAIL when there is nothing better than
     * MIDP's own font. See the file comment. */
    return (draw_profile || vkvm_have_glyph_source()) ? JAVACALL_OK : JAVACALL_FAIL;
}

javacall_result javacall_font_get_info(javacall_font_face face,
                                       javacall_font_style style,
                                       javacall_font_size size,
                                       int *ascent, int *descent, int *leading) {
    (void) face;
    (void) style;
    if (vkvm_font_japanese_enabled()) {
        const vkvm_font_bitmap_profile *p = vkvm_font_bitmap_find(size);
        int scale;
        if (!p) return JAVACALL_FAIL;
        scale = p->scale;
        if (ascent) *ascent = p->strike->ascent * scale;
        if (descent) *descent = p->strike->descent * scale;
        if (leading) *leading = p->line_height - (p->strike->ascent + p->strike->descent) * scale;
        return JAVACALL_OK;
    }
    if (!vkvm_have_glyph_source()) {
        return JAVACALL_FAIL;
    }
    vkvm_font_metrics(NULL, ascent, descent);
    if (leading != NULL) { *leading = FONT_LEADING; }
    return JAVACALL_OK;
}

int javacall_font_get_width(javacall_font_face face, javacall_font_style style,
                            javacall_font_size size,
                            const javacall_utf16 *text, int textLen) {
    int width = 0;
    int i;
    const vkvm_font_bitmap_profile *profile = vkvm_font_bitmap_find(size);

    (void) face;
    if ((!vkvm_have_glyph_source() && !vkvm_font_japanese_enabled()) || text == NULL) {
        return 0;
    }
    for (i = 0; i < textLen; i++) {
        /*
         * Zeroed before every call.
         *
         * The caller owns this struct and a source only fills in the fields it has; a
         * source with no coverage simply does not touch `coverage`, and an uninitialised
         * pointer there would be dereferenced by the compositor. Clearing it is what makes
         * "the source did not set this" mean NULL.
         */
        vkvm_glyph g = { 0, 0, 0, 0, 0, NULL, 0 };
        /*
         * A character the font does not have still advances, by a halfwidth cell.
         * Returning zero for it would make MIDP measure a string shorter than it draws,
         * and the overflow lands in whatever is to the right of the text.
         */
        if (vkvm_font_japanese_enabled()) {
            width += vkvm_font_bitmap_advance(profile, text[i], style);
        } else {
            width += glyph_fn(text[i], &g, glyph_user) ? g.advance : 8;
        }
    }
    return width;
}

/*
 * Blend src over dst in RGB565, with 8-bit coverage.
 *
 * MIDP has no notion of a partially drawn pixel -- gxjport_draw_chars hands over one
 * colour -- so the blending has to happen here, against whatever is already on the screen
 * buffer. That is correct rather than approximate: the buffer is the real destination and
 * text is drawn after the background.
 */
static javacall_pixel blend565(javacall_pixel dst, javacall_pixel src, unsigned a) {
    unsigned dr = (dst >> 11) & 0x1F, dg = (dst >> 5) & 0x3F, db = dst & 0x1F;
    unsigned sr = (src >> 11) & 0x1F, sg = (src >> 5) & 0x3F, sb = src & 0x1F;

    dr = (sr * a + dr * (255 - a) + 127) / 255;
    dg = (sg * a + dg * (255 - a) + 127) / 255;
    db = (sb * a + db * (255 - a) + 127) / 255;
    return (javacall_pixel) ((dr << 11) | (dg << 5) | db);
}

javacall_result javacall_font_draw(javacall_pixel color,
                                   int clipX1, int clipY1, int clipX2, int clipY2,
                                   javacall_pixel *destBuffer,
                                   int destBufferHoriz, int destBufferVert,
                                   int x, int y,
                                   const javacall_utf16 *text, int textLen) {
    int i;

    if ((!vkvm_have_glyph_source() && !vkvm_font_japanese_enabled()) || destBuffer == NULL || text == NULL) {
        return JAVACALL_FAIL;
    }

    /*
     * Clip to the buffer as well as to the caller's rectangle.
     *
     * MIDP's clip comes from the Graphics object and is usually right, but this function
     * writes straight into the screen buffer with no bounds checking underneath it -- a
     * clip one pixel too wide is a memory corruption, not a rendering artefact, and it
     * would appear as damage somewhere else entirely.
     */
    if (clipX1 < 0) { clipX1 = 0; }
    if (clipY1 < 0) { clipY1 = 0; }
    if (clipX2 > destBufferHoriz) { clipX2 = destBufferHoriz; }
    if (clipY2 > destBufferVert)  { clipY2 = destBufferVert;  }

    for (i = 0; i < textLen; i++) {
        vkvm_glyph g = { 0, 0, 0, 0, 0, NULL, 0 };   /* see javacall_font_get_width */
        int row;

        int have = vkvm_font_japanese_enabled()
            ? (draw_profile && vkvm_font_bitmap_lookup(draw_profile, text[i], draw_style, &g, draw_scratch, sizeof(draw_scratch)))
            : (glyph_fn && glyph_fn(text[i], &g, glyph_user));
        if (!have) {
            /* Nothing drawn, but the pen still moves -- see javacall_font_get_width. */
            x += draw_profile ? draw_profile->strike->half_advance : 8;
            continue;
        }

        for (row = 0; row < g.height; row++) {
            /*
             * y is the TOP of the cell, not the baseline.
             *
             * Worth stating because the opposite is the natural assumption and it is
             * wrong: Graphics.drawString anchors on a baseline, so a font implementation
             * expects one. MIDP resolves the anchor before it gets here -- gxj_text.c
             * subtracts the ascent for BASELINE and the whole height for BOTTOM, and
             * passes the top. Assuming a baseline draws every string one ascent too high,
             * which on a 176-pixel screen clips the first line off the top of the display
             * and is otherwise invisible.
             */
            int py = y + row;
            int col;

            if (py < clipY1 || py >= clipY2) {
                continue;
            }
            for (col = 0; col < g.width; col++) {
                int px = x + col;

                if (px < clipX1 || px >= clipX2) {
                    continue;
                }
                if (g.coverage != NULL) {
                    unsigned a = g.coverage[row * g.cov_pitch + col];
                    if (a == 0) {
                        continue;
                    }
                    destBuffer[py * destBufferHoriz + px] =
                        (a == 255) ? color
                                   : blend565(destBuffer[py * destBufferHoriz + px],
                                              color, a);
                } else {
                    const unsigned char *r = g.bits + row * g.bytes_per_row;
                    if (r[col >> 3] & (0x80 >> (col & 7))) {
                        destBuffer[py * destBufferHoriz + px] = color;
                    }
                }
            }
        }
        x += g.advance;
    }
    return JAVACALL_OK;
}

/* ------------------------------------------------------ for the embedder's own screens */

int vkvm_font_draw_ascii(unsigned short *buffer, int bufWidth, int bufHeight,
                         int x, int y, unsigned short color, const char *text) {
    const unsigned char *p;

    if (buffer == NULL || text == NULL) {
        return 0;
    }

    /*
     * The compiled-in font ONLY. The installed glyph source is deliberately not consulted.
     *
     * This draws the embedder's own screens -- "installing", "install failed", the path
     * that could not be found -- and those are the last thing anyone sees when something
     * is wrong. Routing them through the same font MIDP uses means a broken font takes the
     * explanation away with it, and that is not hypothetical: a first attempt at the Vita's
     * system font opened successfully and rendered every glyph blank, so the device showed
     * a moving bar and no text at all, on every screen, with nothing to say why.
     *
     * These screens are ASCII by construction, so nothing is lost by not asking.
     */
    for (p = (const unsigned char *) text; *p != '\0'; p++) {
        const unsigned char *bits;
        int row;

        if (*p < VKVM_ASCII_FIRST || *p > VKVM_ASCII_LAST) {
            x += 8;
            continue;
        }
        bits = vkvm_ascii_font[*p - VKVM_ASCII_FIRST];

        for (row = 0; row < 16; row++) {
            int py = y + row;
            int col;

            if (py < 0 || py >= bufHeight) {
                continue;
            }
            for (col = 0; col < 8; col++) {
                int px = x + col;

                if (px < 0 || px >= bufWidth) {
                    continue;
                }
                if (bits[row] & (0x80 >> col)) {
                    buffer[py * bufWidth + px] = color;
                }
            }
        }
        x += 8;
    }
    return 1;
}
