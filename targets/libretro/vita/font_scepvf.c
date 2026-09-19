/*
 * The PS Vita's own Japanese font, through ScePvf.
 *
 * MOVED OUT OF THE SHARED PORT LAYER, 2026-09-01.
 *
 * This used to sit in javacall/implementation/common/ behind #if defined(__vita__), which
 * meant every target compiled it -- an RP2350 build carried a ScePvf backend it can never
 * reach -- and it put the name of one machine in the layer that is supposed to have none.
 * Splitting it was not merely tidiness: the file held two different things. The ScePvf
 * implementation is here; the "there is no system font" default that every other machine
 * needs is in common/font_system.c, where it belongs.
 *
 * Same shape as targets/rp2350/src/i2c.c: the shared layer defines the interface and the
 * machine supplies what only it can.
 *
 * WHAT THE HARDWARE DOES THAT THE DOCUMENTATION DOES NOT SAY
 *
 * Learned twice, in two different codebases, which is why it is written down here:
 *
 *   - ScePvfCharInfo's bitmapWidth/Height/Left/Top are ALWAYS ZERO on real hardware, while
 *     glyphMetrics in the same struct is correct. Take the size from
 *     scePvfGetCharImageRect() and the placement from horizontalBearingX64/Y64. Getting
 *     this wrong empties every glyph and the API reports no error.
 *   - scePvfSetCharSize() can refuse. Check the return: ignoring it turns "the size was
 *     not set" into "every glyph is 0x0", which looks like a different bug entirely.
 *   - Never return "no ink" as success. The caller stops falling back, and the screen
 *     loses every character including the ones that would explain why.
 */
#include "vkvm_font.h"
#include "vkvm_log.h"

#include <psp2/pvf.h>
#include <stdlib.h>
#include <string.h>

/* 16 pixels, to match what the rest of the port assumes about metrics (midp/font.c
 * reports a 16-pixel cell). A MIDP screen is small; larger text does not fit the
 * layouts MIDP computes from those metrics. */
/*
 * The nominal size, in pixels, and why it is adjustable.
 *
 * At 16 the system font needs an 18-row cell (ascent 14, descent 4, measured on hardware)
 * and gives Latin capitals a 14-pixel advance. Sun's own MIDP font -- the one this MIDP
 * falls back to, and the layout every MIDlet was written against -- is 9x14 and FIXED
 * width. So the system font at 16 is a 29% taller line and a 56% wider capital, and a
 * MIDlet that positions text by hand rather than by stringWidth will run off the screen.
 *
 * Its CJK does match the convention those handsets used: 16 for full-width, 8 for
 * half-width kana, which is exactly what the 16-dot fonts of that era were.
 */
static float pvf_px = 16.0f;

/*
 * The cell is measured, not assumed.
 *
 * It used to be a constant 16 tall with the baseline at 14, which are the dimensions of
 * the built-in ASCII font -- applied to a font that has nothing to do with it. On hardware
 * a 16-pixel system font does not fit: 漢 is 16 rows tall with 13 above the baseline, so it
 * wants rows 1..16 of a cell that ends at 15, and g hangs 5 rows below a baseline with 2
 * rows under it. Every one of those glyphs lost its bottom row or two, which reads as a
 * font that is slightly wrong everywhere rather than as a number that is wrong once.
 *
 * So ask the font. The maxima below are bounds on what will be believed, not the cell.
 */
#define GLYPH_H_MAX    24
#define GLYPH_W_MAX    24
#define GLYPH_BYTES    (GLYPH_W_MAX / 8 * GLYPH_H_MAX)   /* 1bpp, 3 bytes per row */

static int g_cell_h = 16;   /* set by measure_cell() at open */
static int g_ascent = 14;

/*
 * The 8bpp buffer ScePvf renders into, and a pen position well inside it.
 *
 * Everything here is measured from where the pen was put, and nothing is derived from the
 * bearings. That is a deliberate retreat from the previous version, which passed a buffer
 * exactly the size of the glyph with the pen at its corner and then re-applied the bearings
 * when placing it. Two things went wrong with that and both were invisible:
 *
 *   - ScePvf draws at pen + bearingX, so with the pen at column 0 the ink started at
 *     column bearingX of a buffer only as wide as the ink -- and the last bearingX columns
 *     fell outside it. On hardware う lost its right edge and ｱ lost its top bar.
 *   - the bearings were then added a second time when copying into the cell.
 *
 * The one thing this API certainly does is draw a glyph with its pen where it is told. So
 * put the pen in the middle of a buffer big enough that nothing can reach an edge, find
 * the ink, and read its position off the pen. Bearings are not consulted at all; the
 * advance still comes from the metrics, which were always right.
 */
#define SCRATCH_W 48
#define SCRATCH_H 48
#define PEN_X     12
#define PEN_Y     32

/*
 * Direct-mapped, 512 entries.
 *
 * Direct-mapped rather than LRU on purpose: a MIDlet's text is a small, stable set of
 * characters, so collisions are rare and the code that has to be right is short. An LRU
 * here would be more code in a path that runs per character per frame.
 */
/* Must match midp/font.c: the compositor places the cell's top at the y it is given and
 * the baseline sits g_ascent rows down -- which midp/font.c reads back through
 * vkvm_font_metrics(). Getting these two out of step moves every
 * glyph vertically, which looks like a font that is subtly wrong rather than a number
 * that is. */
#define CACHE_SIZE 512

typedef struct {
    unsigned int  codepoint;        /* 0 = empty */
    unsigned char width;            /* columns that have ink: the compositor's loop bound */
    unsigned char advance;          /* how far the pen moves: from the metrics */
    unsigned char bits[GLYPH_BYTES];             /* kept for callers that want 1bpp */
    unsigned char cov[GLYPH_W_MAX * GLYPH_H_MAX]; /* 8-bit coverage; what is drawn */
} CacheEntry;

static ScePvfLibId   pvf_lib;
static ScePvfFontId  pvf_font;
static CacheEntry   *cache;
static unsigned char scratch[SCRATCH_W * SCRATCH_H];   /* 8bpp from ScePvf */

/* ScePvf wants an allocator. Plain malloc; the font library asks for very little and
 * asks rarely. */
static void *pvf_alloc(void *data, unsigned int size) {
    (void) data;
    return malloc(size);
}

static void pvf_free(void *data, void *p) {
    (void) data;
    free(p);
}

static void *pvf_realloc(void *data, void *p, unsigned int size) {
    (void) data;
    return realloc(p, size);
}

/*
 * Is this a character that is SUPPOSED to have no ink?
 *
 * The distinction matters because "no ink" is otherwise treated as a failure, and it has
 * to be: a source that reports success with an empty bitmap makes the caller draw nothing
 * and stop looking, which removes all text and any explanation of why. A space is the one
 * case where empty is the right answer.
 */
static int is_blank_char(unsigned int codepoint) {
    return codepoint == 0x20 ||     /* space */
           codepoint == 0xA0 ||     /* no-break space */
           codepoint == 0x3000;     /* ideographic space */
}

/*
 * Measure the cell the font actually needs, in rows above and below the baseline.
 *
 * Probes rather than scePvfGetFontInfo's maxIGlyphMetrics: that reports the largest glyph
 * in a 15,444-character font, which on hardware is not a character any MIDlet draws, and
 * sizing every line to it wastes rows on every line. These ten cover the extremes that do
 * occur -- capitals, descenders, kana, kanji -- and the cost of being wrong is one clipped
 * row on a character outside the set, not invisible text.
 */
static int rasterise(unsigned int codepoint, int *x0, int *y0, int *x1, int *y1);
static int render(unsigned int codepoint, CacheEntry *out);

static void measure_cell(void) {
    static const unsigned int probes[] = {
        'M', 'g', 'y', 'Q', '1', 'I', 'j', '(', '@',
        0x3042 /* あ */, 0x3079 /* べ */, 0x307D /* ぽ */,
        0x30FC /* ー */, 0x6F22 /* 漢 */,
        0xFF71 /* ｱ */, 0xFF9E /* ﾞ */, 0xFF6F /* ｯ */
    };
    int ascent = 0, descent = 0;
    unsigned i;

    for (i = 0; i < sizeof(probes) / sizeof(probes[0]); i++) {
        int x0, y0, x1, y1, above, below;

        if (!rasterise(probes[i], &x0, &y0, &x1, &y1)) {
            continue;
        }
        above = PEN_Y - y0;         /* rows the ink reaches above the baseline */
        below = y1 - PEN_Y + 1;     /* and below it */
        if (above > ascent)  { ascent  = above; }
        if (below > descent) { descent = below; }
    }

    if (ascent <= 0) {
        ascent = 14;            /* nothing answered; keep the old assumption */
    }
    if (descent < 0) {
        descent = 0;
    }
    if (ascent > GLYPH_H_MAX - 1) {
        ascent = GLYPH_H_MAX - 1;
    }
    if (ascent + descent > GLYPH_H_MAX) {
        descent = GLYPH_H_MAX - ascent;
    }

    g_ascent = ascent;
    g_cell_h = ascent + descent;
    vkvm_log_printf("[vkvm] ScePvf: cell %d px (ascent %d, descent %d)\n",
                    g_cell_h, ascent, descent);
}

/*
 * Print a glyph to the log as text.
 *
 * The screen is the thing under suspicion, so it cannot be the thing that reports. Three
 * rounds of this file were spent inferring what the rasteriser did from what the display
 * showed, which conflated "the glyph was never drawn" with "the glyph was drawn and then
 * clipped" with "the glyph is there and the picture is stretched". Twenty lines of dots
 * separates all three, and it costs one log block at startup.
 *
 * The cell is printed with '|' at the advance, so overhang is visible as ink past the bar.
 */
static void dump_glyph(unsigned int codepoint) {
    CacheEntry e;
    char       line[GLYPH_W_MAX + 8];
    int        row, col;

    memset(&e, 0, sizeof(e));
    if (!render(codepoint, &e)) {
        vkvm_log_printf("[vkvm] ScePvf: U+%04X no ink\n", codepoint);
        return;
    }
    vkvm_log_printf("[vkvm] ScePvf: U+%04X ink %d wide, advance %d, cell %dx%d\n",
                    codepoint, (int) e.width, (int) e.advance, GLYPH_W_MAX, g_cell_h);
    for (row = 0; row < g_cell_h; row++) {
        int n = 0;
        for (col = 0; col < (int) e.width; col++) {
            unsigned char a = e.cov[row * GLYPH_W_MAX + col];
            if (col == (int) e.advance) { line[n++] = '|'; }
            line[n++] = (a == 0) ? '.' : (a < 96 ? '-' : (a < 192 ? '+' : '#'));
        }
        line[n] = 0;
        vkvm_log_printf("[vkvm] %s%s\n", (row == g_ascent) ? ">" : " ", line);
    }
}


/*
 * Draw one glyph into `scratch` with its pen at (PEN_X, PEN_Y) and report the bounding box
 * of the ink, inclusive, in buffer coordinates. Returns 0 when the glyph produced nothing.
 */
static int rasterise(unsigned int codepoint, int *x0, int *y0, int *x1, int *y1) {
    ScePvfUserImageBufferRec image;
    int attempt;

    for (attempt = 0; attempt < 2; attempt++) {
        int x, y, found = 0;

        memset(scratch, 0, sizeof(scratch));
        image.pixelFormat  = SCE_PVF_USERIMAGE_DIRECT8;
        image.xPos64       = (ScePvfS32) (PEN_X << 6);
        image.yPos64       = (ScePvfS32) (PEN_Y << 6);
        image.bytesPerLine = (ScePvfU16) SCRATCH_W;
        image.reserved     = 0;
        image.buffer       = scratch;

        if (attempt == 0) {
            /* The whole buffer is fair game. */
            image.rect.width  = (ScePvfU16) SCRATCH_W;
            image.rect.height = (ScePvfU16) SCRATCH_H;
        } else {
            /*
             * Fallback for a build that refuses a rect bigger than the glyph: ask for the
             * glyph's own size, grown to reach the pen. Same pen, so the measurements below
             * still mean the same thing.
             */
            ScePvfIrect r;
            memset(&r, 0, sizeof(r));
            if (scePvfGetCharImageRect(pvf_font, codepoint, &r) < 0) {
                return 0;
            }
            image.rect.width  = (ScePvfU16) (PEN_X + r.width  + 8 > SCRATCH_W
                                             ? SCRATCH_W : PEN_X + r.width  + 8);
            image.rect.height = (ScePvfU16) (PEN_Y + r.height + 8 > SCRATCH_H
                                             ? SCRATCH_H : PEN_Y + r.height + 8);
        }

        if (scePvfGetCharGlyphImage(pvf_font, codepoint, &image) < 0) {
            continue;
        }

        *x0 = SCRATCH_W; *y0 = SCRATCH_H; *x1 = -1; *y1 = -1;
        for (y = 0; y < SCRATCH_H; y++) {
            for (x = 0; x < SCRATCH_W; x++) {
                if (scratch[y * SCRATCH_W + x] == 0) {
                    continue;
                }
                found = 1;
                if (x < *x0) { *x0 = x; }
                if (x > *x1) { *x1 = x; }
                if (y < *y0) { *y0 = y; }
                if (y > *y1) { *y1 = y; }
            }
        }
        if (found) {
            return 1;
        }
    }
    return 0;
}

static int render(unsigned int codepoint, CacheEntry *out) {
    ScePvfCharInfo info;
    int            x0, y0, x1, y1, sx, sy;
    int            adv, ink = 0, right = 0;

    memset(out->bits, 0, sizeof(out->bits));
    memset(out->cov, 0, sizeof(out->cov));
    out->width   = 8;
    out->advance = 8;

    if (scePvfGetCharInfo(pvf_font, codepoint, &info) < 0) {
        return 0;
    }
    adv = (int) (info.glyphMetrics.horizontalAdvance64 >> 6);
    if (adv <= 0 || adv > GLYPH_W_MAX) {
        adv = (codepoint < 0x80) ? 8 : 16;
    }
    out->advance = (unsigned char) adv;
    out->width   = (unsigned char) adv;

    if (!rasterise(codepoint, &x0, &y0, &x1, &y1)) {
        /* Genuinely empty. Only a space is allowed to be -- see below. */
        return is_blank_char(codepoint);
    }

    /*
     * Pen-relative placement: the pen maps to column 0 of the cell, on the baseline, and
     * the baseline is g_ascent rows down from the cell's top.
     */
    for (sy = y0; sy <= y1; sy++) {
        int dy = sy - PEN_Y + g_ascent;

        if (dy < 0 || dy >= g_cell_h) {
            continue;
        }
        for (sx = x0; sx <= x1; sx++) {
            int           dx = sx - PEN_X;
            unsigned char a;

            if (dx < 0 || dx >= GLYPH_W_MAX) {
                continue;
            }
            a = scratch[sy * SCRATCH_W + sx];
            if (a == 0) {
                continue;
            }
            /*
             * The coverage is what gets drawn. The 1bpp copy is kept only so a caller that
             * cannot blend still gets something, and its threshold is deliberately low --
             * half loses every thin stroke, which is most of the punctuation and a lot of
             * kana.
             */
            out->cov[dy * GLYPH_W_MAX + dx] = a;
            if (a >= 64) {
                out->bits[dy * (GLYPH_W_MAX / 8) + (dx >> 3)] |=
                    (unsigned char) (0x80 >> (dx & 7));
            }
            if (dx >= right) { right = dx + 1; }
            ink = 1;
        }
    }

    /*
     * Draw everything that has ink, even past the advance.
     *
     * The compositor's loop stops at `width`, so a width taken from the advance clips any
     * glyph that overhangs it -- and overhang is normal, not exceptional. The pen still
     * moves by the advance; only the drawing extends.
     */
    if (right > out->width) {
        out->width = (unsigned char) right;
    }

    /*
     * No ink is a FAILURE here, and this is the rule the first two attempts at this file
     * each got wrong in a different branch. Reporting success with an empty cell is what
     * silently removes every character on the screen, including the ones that would say
     * so. Returning zero hands the character back to the built-in font.
     */
    return ink;
}

static int lookup(unsigned int codepoint, vkvm_glyph *out, void *user) {
    CacheEntry *e;

    (void) user;
    if (cache == NULL || codepoint == 0) {
        return 0;
    }
    e = &cache[codepoint % CACHE_SIZE];
    if (e->codepoint != codepoint) {
        if (!render(codepoint, e)) {
            return 0;
        }
        e->codepoint = codepoint;
    }

    out->bits          = e->bits;
    out->width         = e->width;
    out->height        = g_cell_h;
    out->bytes_per_row = GLYPH_W_MAX / 8;
    out->advance       = e->advance;
    out->coverage      = e->cov;
    out->cov_pitch     = GLYPH_W_MAX;
    return 1;
}

int vkvm_font_load_system(void) {
    ScePvfInitRec init;
    ScePvfError   err = 0;

    if (pvf_font != 0) {
        return 1;
    }

    memset(&init, 0, sizeof(init));
    init.userData    = NULL;
    init.maxNumFonts = 1;
    init.cache       = NULL;    /* no external glyph cache; this file keeps its own */
    init.reserved    = NULL;
    init.allocFunc   = pvf_alloc;
    init.reallocFunc = pvf_realloc;
    init.freeFunc    = pvf_free;

    pvf_lib = scePvfNewLib(&init, &err);
    if (err != 0) {
        vkvm_log_printf("[vkvm] ScePvf: scePvfNewLib failed (0x%x)\n", (unsigned) err);
        return 0;
    }
    scePvfSetResolution(pvf_lib, 72.0f, 72.0f);

    pvf_font = scePvfOpenDefaultJapaneseFontOnSharedMemory(pvf_lib, &err);
    if (err != 0) {
        vkvm_log_printf("[vkvm] ScePvf: could not open the system font (0x%x)\n",
                        (unsigned) err);
        scePvfDoneLib(pvf_lib);
        pvf_lib = 0;
        return 0;
    }
    /*
     * Check what SetCharSize says.
     *
     * The miniJVM core's core_font.c found on hardware that this call can be REJECTED --
     * and that ignoring its return value turns "the size was never set" into "every glyph
     * is 0x0", which is a much harder thing to read. The advances this build reports back
     * are consistent with 16 pixels, so the size does take here, but the failure is worth
     * naming rather than inferring.
     */
    {
        ScePvfError e_size = scePvfSetCharSize(pvf_font, pvf_px, pvf_px);
        ScePvfFontInfo fi;

        vkvm_log_printf("[vkvm] ScePvf: SetCharSize(%d) -> 0x%08X\n",
                        (int) pvf_px, (unsigned) e_size);

        memset(&fi, 0, sizeof(fi));
        if (scePvfGetFontInfo(pvf_font, &fi) == 0) {
            vkvm_log_printf("[vkvm] ScePvf: font has %u chars, max glyph %ux%u\n",
                            (unsigned) fi.numChars,
                            (unsigned) (fi.maxIGlyphMetrics.width64 >> 6),
                            (unsigned) (fi.maxIGlyphMetrics.height64 >> 6));
        }
    }

    /*
     * List what the machine actually has.
     *
     * The question this answers is whether any installed font is fixed-pitch, and it
     * cannot be answered from the header: ScePvf's family codes are SANSERIF, SERIF and
     * ROUNDED, with no monospace among them. But the STYLE codes do include NARROW, which
     * is the condensed cut that half-width Latin was drawn as on the handsets of the
     * period, so what is installed is worth knowing rather than assuming.
     */
    {
        ScePvfError      e_list = 0;
        ScePvfInt        n      = scePvfGetNumFontList(pvf_lib, &e_list);
        ScePvfFontStyleInfo list[24];

        vkvm_log_printf("[vkvm] ScePvf: %d fonts installed (err 0x%08X)\n",
                        (int) n, (unsigned) e_list);
        if (n > 0) {
            ScePvfInt want = (n > (ScePvfInt) (sizeof(list) / sizeof(list[0])))
                             ? (ScePvfInt) (sizeof(list) / sizeof(list[0])) : n;

            memset(list, 0, sizeof(list));
            if (scePvfGetFontList(pvf_lib, list, want) == 0) {
                ScePvfInt i;
                for (i = 0; i < want; i++) {
                    /* The name fields are not guaranteed to be terminated. */
                    char name[SCE_PVF_FONTNAME_LENGTH + 1];
                    char style[SCE_PVF_STYLENAME_LENGTH + 1];
                    char file[SCE_PVF_FONTFILENAME_LENGTH + 1];

                    memcpy(name, list[i].fontName, SCE_PVF_FONTNAME_LENGTH);
                    memcpy(style, list[i].styleName, SCE_PVF_STYLENAME_LENGTH);
                    memcpy(file, list[i].fileName, SCE_PVF_FONTFILENAME_LENGTH);
                    name[SCE_PVF_FONTNAME_LENGTH] = 0;
                    style[SCE_PVF_STYLENAME_LENGTH] = 0;
                    file[SCE_PVF_FONTFILENAME_LENGTH] = 0;

                    vkvm_log_printf("[vkvm] ScePvf: [%2d] family %u style %u/%u lang %u "
                                    "\"%s\" \"%s\" %s\n",
                                    (int) i, (unsigned) list[i].familyCode,
                                    (unsigned) list[i].style, (unsigned) list[i].subStyle,
                                    (unsigned) list[i].languageCode,
                                    name, style, file);
                }
            }
        }
    }

    measure_cell();

    cache = (CacheEntry *) calloc(CACHE_SIZE, sizeof(CacheEntry));
    if (cache == NULL) {
        scePvfClose(pvf_font);
        pvf_font = 0;
        scePvfDoneLib(pvf_lib);
        pvf_lib = 0;
        return 0;
    }

    /*
     * Prove it works before committing to it.
     *
     * Installing a source that renders nothing takes ALL text away -- MIDP's and the
     * core's own -- and leaves no way to say so on screen. That happened. One glyph is
     * enough to tell a working font from a silent one, and 'M' is a glyph every font has
     * and no font renders blank.
     */
    /*
     * Report the metrics for a few characters.
     *
     * The geometry of this API cannot be read off its header -- whether bitmapTop counts
     * rows above the baseline, whether the pen position is the baseline or the corner --
     * and getting it wrong produces text that is placed outside its cell and therefore
     * invisible, with no error anywhere. One line per character settles it from a log,
     * which is the only channel there is when the screen is the thing that is broken.
     *
     * "raw" is the ink ScePvf produced; "cell" is what survived being placed. raw > 0 with
     * cell == 0 means this file is putting the glyph in the wrong place, which is a very
     * different problem from raw == 0.
     */
    {
        static const unsigned int probes[] = {
            'M', 'I', 0x3046 /* う */, 0xFF71 /* ｱ */, 0x6F22 /* 漢 */
        };
        unsigned i;

        for (i = 0; i < sizeof(probes) / sizeof(probes[0]); i++) {
            dump_glyph(probes[i]);
        }
    }

    {
        CacheEntry probe;
        if (!render('M', &probe)) {
            vkvm_log_printf("[vkvm] ScePvf: opened but renders nothing; "
                            "keeping the built-in font\n");
            free(cache);
            cache = NULL;
            scePvfClose(pvf_font);
            pvf_font = 0;
            scePvfDoneLib(pvf_lib);
            pvf_lib = 0;
            return 0;
        }
    }

    vkvm_set_glyph_source(lookup, NULL);
    vkvm_log_printf("[vkvm] ScePvf: system font opened (%d px, %d-entry cache)\n",
                    (int) pvf_px, CACHE_SIZE);
    return 1;
}

void vkvm_font_set_size(int px) {
    if (px >= 8 && px <= GLYPH_H_MAX) {
        pvf_px = (float) px;
    }
}

void vkvm_font_metrics(int *height, int *ascent, int *descent) {
    if (pvf_font == 0) {
        /* No system font open: the glyphs are the Unifont ones or the built-in ASCII
         * font, both of which are 16 tall with the baseline at 14. */
        if (height  != NULL) { *height  = 16; }
        if (ascent  != NULL) { *ascent  = 14; }
        if (descent != NULL) { *descent = 2;  }
        return;
    }
    if (height  != NULL) { *height  = g_cell_h; }
    if (ascent  != NULL) { *ascent  = g_ascent; }
    if (descent != NULL) { *descent = g_cell_h - g_ascent; }
}
