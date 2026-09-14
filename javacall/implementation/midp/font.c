/*
 * Text.
 *
 * Four entry points, and implementing them takes text rendering away from MIDP entirely:
 * gxjport_draw_chars calls javacall_font_set_font first and gives up on anything but
 * JAVACALL_OK, falling back to MIDP's own 256-glyph bitmap font. That fallback is what
 * draws the Latin text in this port today.
 *
 * So the rule this file is built around: DECLINE UNLESS WE CAN ACTUALLY DO BETTER. With
 * no glyph source installed, set_font fails and MIDP keeps its own font -- readable
 * English -- rather than getting a font that renders half the characters as blanks. A
 * font that is worse than the fallback is not an improvement, and on a device the
 * difference is only visible in a photograph.
 *
 * The rendering is 1bpp glyphs composited into MIDP's RGB565 buffer with clipping. There
 * is no antialiasing and no kerning: Unifont is a bitmap font at one size, the Vita's
 * ScePvf will replace this whole file's glyph source rather than its compositor, and MIDP
 * screens are 176 pixels wide -- subpixel positioning would cost more than it buys.
 *
 * SIZES. Unifont is 16 pixels, full stop, so all three MIDP sizes report the same
 * metrics. Reporting that honestly is the point: claiming a smaller size and then drawing
 * 16 pixels would push text out of every box MIDP measured.
 *
 * AN EARLIER VERSION OF THIS COMMENT SAID MIDP'S OWN FONT HAS THREE SIZES. IT HAS ONE.
 * gxj_font_bitmap.c holds a single bitmap whose header is 09 0e 0b 03 00 -- 9 wide, 14
 * high, ascent 11 -- and the four FontBitmaps entries are CHARACTER RANGES, not sizes.
 * gx_get_fontinfo() takes a size argument and never reads it. So a MIDlet that lays out
 * with SIZE_SMALL gets the same rows either way, and this file is not the reason.
 * Measured with content/SizeMIDlet.java; the numbers are in docs/FONT.md.
 */

#include <javacall_font.h>

#include "vkvm_font.h"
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

void vkvm_set_glyph_source(vkvm_glyph_fn fn, void *user) {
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
    (void) style;
    (void) size;

    /* The whole design hinges on this returning FAIL when there is nothing better than
     * MIDP's own font. See the file comment. */
    return vkvm_have_glyph_source() ? JAVACALL_OK : JAVACALL_FAIL;
}

javacall_result javacall_font_get_info(javacall_font_face face,
                                       javacall_font_style style,
                                       javacall_font_size size,
                                       int *ascent, int *descent, int *leading) {
    (void) face;
    (void) style;
    (void) size;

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

    (void) face;
    (void) style;
    (void) size;

    if (!vkvm_have_glyph_source() || text == NULL) {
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
        width += glyph_fn(text[i], &g, glyph_user) ? g.advance : 8;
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

    if (!vkvm_have_glyph_source() || destBuffer == NULL || text == NULL) {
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

        if (!glyph_fn(text[i], &g, glyph_user)) {
            /* Nothing drawn, but the pen still moves -- see javacall_font_get_width. */
            x += 8;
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
