/*
 * Glyphs.
 *
 * MIDP has its own bitmap font and uses it whenever the platform declines to supply one --
 * gxjport_draw_chars falls back the moment javacall_font_set_font returns anything but
 * JAVACALL_OK. That fallback is why text renders in this port today with no font code at
 * all, and it is also why it renders only Latin: the built-in font is 256 glyphs.
 *
 * So implementing javacall_font is not "adding a font", it is TAKING OVER ALL TEXT. The
 * safety property that follows is the important one, and this interface is shaped around
 * it: if no glyph source is installed, or the one installed cannot be used, the port must
 * decline and leave MIDP's own font in place. A half-working font is worse than none --
 * it replaces a screen that reads in English with a screen of blanks.
 *
 * The same split as video and input: one function pointer, and the target-specific half
 * is a file of its own.
 *
 *   the Vita          scePvfOpenDefaultJapaneseFontOnSharedMemory -- the system font,
 *                     nothing to ship, nothing to license, wide coverage
 *   this desktop      GNU Unifont's .hex, which is 1bpp 8x16 and 16x16 and needs no
 *                     rasteriser at all
 *
 * The miniJVM side reached the same arrangement from the other direction: core_font.c is
 * 436 lines of which the Vita-specific part is 33, and MIDPath and miniJVM are untouched.
 */

#ifndef VKVM_FONT_H
#define VKVM_FONT_H

/** One glyph, as a 1bpp bitmap. Rows are MSB-first, padded to whole bytes. */
typedef struct {
    const unsigned char *bits;
    int width;          /* in pixels; 8 for halfwidth, 16 for fullwidth */
    int height;
    int bytes_per_row;
    int advance;        /* how far the pen moves, usually == width */

    /*
     * Optional: 8-bit coverage, one byte per pixel, `cov_pitch` bytes per row.
     *
     * A source that rasterises with antialiasing should supply this INSTEAD of relying on
     * `bits` alone, and here is why. Reducing coverage to one bit throws away every
     * partially covered pixel, and a stroke one pixel wide that does not land exactly on
     * the grid is entirely partial -- so it disappears. On hardware that removed the
     * prolonged sound mark, the capital I, the digit 1, and one stroke of フ, turning it
     * into ノ. The characters that vanish are the ones made of thin lines, which is most
     * of the punctuation and a good deal of kana.
     *
     * With coverage present the compositor blends instead of testing, and a half-covered
     * pixel is drawn half-strength rather than not at all.
     *
     * NULL when the source has only a bitmap, which is the honest answer for a bitmap
     * font -- the built-in ASCII one is exactly that.
     */
    const unsigned char *coverage;
    int cov_pitch;
} vkvm_glyph;

/**
 * Look up one code point.
 *
 * @return non-zero if the glyph was produced. Returning zero for a character the source
 *         does not have is correct and expected -- the caller draws nothing rather than
 *         drawing the wrong thing, and a missing character is easier to diagnose on a
 *         photograph than a substituted one.
 *
 * The returned bits must stay valid until the next call for the same source. A source
 * that owns a cache may reuse one buffer; nothing holds the pointer.
 */
typedef int (*vkvm_glyph_fn)(unsigned int codepoint, vkvm_glyph *out, void *user);

/**
 * Install a glyph source, or pass NULL to go back to MIDP's built-in font.
 *
 * Must be called before the VM starts. MIDP asks for font metrics while it builds the
 * display and lays out from them.
 */
void vkvm_set_glyph_source(vkvm_glyph_fn fn, void *user);

/** Non-zero if a source is installed. javacall_font_set_font declines when it is not. */
int vkvm_have_glyph_source(void);

/**
 * The built-in source: GNU Unifont's .hex, from $VKVM_FONT_HEX.
 *
 * Installed automatically when that variable is set and the file loads. Nothing is
 * shipped with this project -- the file is 3.7 MB and its own licence -- so an
 * unconfigured build keeps MIDP's font and its Latin-only coverage.
 *
 * @return non-zero if a font was loaded and installed
 */
int vkvm_font_load_unifont(const char *path);

/**
 * The system font, where the machine has one.
 *
 * On a PS Vita this opens the console's own Japanese font through ScePvf: nothing to
 * ship, nothing to license, and far wider coverage than anything this project would
 * package. Everywhere else it does nothing and returns zero, so a caller can try this
 * first and fall back to a file without knowing which target it is on.
 *
 * @return non-zero if a system font was opened and installed
 */
int vkvm_font_load_system(void);

/*
 * The cell the installed glyph source needs: total height, and how much of it is above
 * the baseline.
 *
 * A runtime value because the two sources do not agree. The built-in ASCII font is 8x16
 * with the baseline at 14; the Vita's system font at the same nominal size needs a taller
 * cell, because kanji reach higher and descenders fall further. Hard-coding either set of
 * numbers clips the other one's glyphs, and clipped glyphs look like a font that renders
 * slightly wrong rather than like a number that is wrong.
 */
void vkvm_font_metrics(int *height, int *ascent, int *descent);

/*
 * Ask for a nominal pixel size before loading a scalable source. Ignored by the bitmap
 * sources, which are the size they are.
 */
void vkvm_font_set_size(int px);

/* Optional built-in Japanese bitmap source.  The argument is a build/runtime
 * profile name (compact, standard, or roomy); NULL disables it. */
int vkvm_font_load_japanese(const char *profile);
int vkvm_font_japanese_enabled(void);
void vkvm_font_japanese_metrics(int *height, int *ascent, int *descent);

/**
 * Draw an ASCII string into an RGB565 buffer, using the installed glyph source.
 *
 * Not part of javacall: this is for whatever is embedding the port to draw its OWN
 * overlays -- a loading screen, a diagnostic, an error the VM never got far enough to
 * report. Those screens exist before MIDP does, so they cannot use MIDP's text drawing,
 * and a frontend that has to say "installing" needs some way to say it.
 *
 * This project has needed exactly this twice: the miniJVM core carries a hand-entered
 * bitmap font in core_video.c for its boot screen, and the device work has repeatedly
 * turned on being able to read something off a photograph.
 *
 * @return non-zero if anything was drawn. Zero means no glyph source, and the caller
 *         should fall back to something that does not need one -- a bar, a blinking
 *         marker -- rather than showing an empty screen.
 */
int vkvm_font_draw_ascii(unsigned short *buffer, int bufWidth, int bufHeight,
                         int x, int y, unsigned short color, const char *text);

#endif /* VKVM_FONT_H */
