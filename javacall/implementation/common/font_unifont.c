/*
 * GNU Unifont's .hex, as a glyph source.
 *
 * The format is one line per code point:
 *
 *     0041:0000000018242442427E424242420000        8x16,  32 hex digits
 *     3042:00000400020002C01F000480048007E0...     16x16, 64 hex digits
 *
 * Sixteen rows, one or two bytes each, MSB first -- which is exactly the layout
 * vkvm_font.h asks for, so there is no rasteriser here and no conversion. That is the
 * whole reason this format was chosen for the desktop side: a TrueType path would mean
 * linking FreeType into a build that has to run on a Vita, and the Vita is going to use
 * its own system font anyway.
 *
 * MEMORY. The whole file is parsed at load into a flat array: 57,000 glyphs of 32 bytes
 * plus a 4-byte code point is about 2 MB, and the array is sorted so lookup is a binary
 * search. Keeping the file open and seeking per glyph would be smaller but would put a
 * read in the middle of text drawing, which happens per string; and on the target that
 * actually cares about memory -- the Vita -- this file is not used at all.
 */

#include "vkvm_font.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    unsigned int  codepoint;
    unsigned char width;            /* 8 or 16 */
    unsigned char bits[32];         /* 16 rows x up to 2 bytes */
} Glyph;

static Glyph *glyphs;
static int    glyph_count;

static int hexval(int c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static int compare_glyphs(const void *a, const void *b) {
    unsigned int x = ((const Glyph *) a)->codepoint;
    unsigned int y = ((const Glyph *) b)->codepoint;
    return (x < y) ? -1 : (x > y) ? 1 : 0;
}

static int lookup(unsigned int codepoint, vkvm_glyph *out, void *user) {
    int lo = 0, hi = glyph_count - 1;

    (void) user;
    if (glyphs == NULL) {
        return 0;
    }
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (glyphs[mid].codepoint < codepoint) {
            lo = mid + 1;
        } else if (glyphs[mid].codepoint > codepoint) {
            hi = mid - 1;
        } else {
            out->bits         = glyphs[mid].bits;
            out->width        = glyphs[mid].width;
            out->height       = 16;
            out->bytes_per_row = (glyphs[mid].width == 16) ? 2 : 1;
            out->advance      = glyphs[mid].width;
            return 1;
        }
    }
    return 0;
}

int vkvm_font_load_unifont(const char *path) {
    FILE *f;
    char  line[256];
    int   cap = 4096;
    int   n = 0;
    Glyph *arr;

    if (path == NULL || *path == '\0') {
        return 0;
    }
    f = fopen(path, "r");
    if (f == NULL) {
        return 0;
    }

    arr = (Glyph *) malloc((size_t) cap * sizeof(Glyph));
    if (arr == NULL) {
        fclose(f);
        return 0;
    }

    while (fgets(line, sizeof(line), f) != NULL) {
        unsigned int cp = 0;
        const char  *p = line;
        int          digits, i;

        /* code point, then ':' */
        for (i = 0; i < 6; i++) {
            int v = hexval((unsigned char) *p);
            if (v < 0) {
                break;
            }
            cp = (cp << 4) | (unsigned int) v;
            p++;
        }
        if (i == 0 || *p != ':') {
            continue;               /* comment or damage: skip, do not fail the load */
        }
        p++;

        for (digits = 0; hexval((unsigned char) p[digits]) >= 0; digits++) {
            /* count */
        }
        /* Only the two widths Unifont uses. Anything else is a file this code does not
         * understand, and guessing at it would produce garbled text rather than none. */
        if (digits != 32 && digits != 64) {
            continue;
        }

        if (n == cap) {
            Glyph *bigger;
            cap *= 2;
            bigger = (Glyph *) realloc(arr, (size_t) cap * sizeof(Glyph));
            if (bigger == NULL) {
                free(arr);
                fclose(f);
                return 0;
            }
            arr = bigger;
        }

        arr[n].codepoint = cp;
        arr[n].width     = (unsigned char) ((digits == 64) ? 16 : 8);
        memset(arr[n].bits, 0, sizeof(arr[n].bits));
        for (i = 0; i < digits / 2; i++) {
            arr[n].bits[i] = (unsigned char)
                ((hexval((unsigned char) p[i * 2]) << 4) |
                  hexval((unsigned char) p[i * 2 + 1]));
        }
        n++;
    }
    fclose(f);

    if (n == 0) {
        free(arr);
        return 0;
    }

    /* Unifont's file is already in order, but nothing guarantees it and a binary search
     * over an unsorted array fails silently -- as missing characters, which look exactly
     * like characters the font does not have. */
    qsort(arr, (size_t) n, sizeof(Glyph), compare_glyphs);

    free(glyphs);
    glyphs      = arr;
    glyph_count = n;

    vkvm_set_glyph_source(lookup, NULL);
    return 1;
}
