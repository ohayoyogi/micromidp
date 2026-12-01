/* Portable runtime regression: real javacall renderer, independent native test strikes. */
#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>
#include <javacall_font.h>
#include "vkvm_font_bitmap.h"

#define MAX_PIXELS (64 * 64)
static unsigned char full[4][2 * 32 * 2];
static unsigned char ascii[4][95 * 32];
static unsigned char kana[4][63 * 32];
static vkvm_font_bitmap_strike strikes[4];
static const unsigned short keys[] = {0x1234, 0x4567};
static const unsigned short ordinals[] = {1, 0};
static vkvm_font_bitmap_profile profiles[3];
static vkvm_font_bitmap_pack pack = {keys, 2, ordinals, profiles, 3, "synthetic"};
static const int widths[] = {10, 12, 14, 16};
static const int heights[] = {11, 12, 14, 16};
static const int ascents[] = {9, 10, 12, 14};

static int pixel(const vkvm_glyph *g, int x, int y) {
    return (g->bits[y * g->bytes_per_row + (x >> 3)] >> (7 - (x & 7))) & 1;
}

static void set_source(unsigned char *p, int pitch, int x, int y) {
    p[y * pitch + (x >> 3)] |= (unsigned char)(0x80 >> (x & 7));
}

static void prepare(void) {
    int i;
    for (i = 0; i < 4; ++i) {
        int height = heights[i], width = widths[i];
        strikes[i].width = width; strikes[i].height = height;
        strikes[i].ascent = ascents[i]; strikes[i].descent = 2;
        strikes[i].full_advance = width; strikes[i].half_advance = width / 2;
        strikes[i].full_stride = 2; strikes[i].half_stride = 1;
        strikes[i].full_bits = full[i]; strikes[i].half_bits = ascii[i];
        strikes[i].kana_bits = kana[i]; strikes[i].kana_count = 63;
        /* Keys deliberately map to reversed ordinals. */
        set_source(full[i], 2, width - 1, height - 1);
        set_source(full[i] + 2 * height, 2, 1, 0);
        set_source(ascii[i] + ('A' - 32) * height, 1, 1, 1);
        set_source(kana[i], 1, 2, 2);
    }
}

static void install_profile(int which) {
    int a = which == 0 ? 0 : 1;
    int b = which == 0 ? 1 : which == 1 ? 2 : 3;
    int c = which == 0 ? 2 : which == 1 ? 3 : 1;
    profiles[0].strike = &strikes[a]; profiles[0].scale = 1;
    profiles[1].strike = &strikes[b]; profiles[1].scale = 1;
    profiles[2].strike = &strikes[c]; profiles[2].scale = which == 2 ? 2 : 1;
    for (a = 0; a < 3; ++a) {
        profiles[a].native_size = profiles[a].strike->width * profiles[a].scale;
        profiles[a].line_height = profiles[a].strike->height * profiles[a].scale;
    }
    vkvm_font_install_bitmap(&pack);
    assert(vkvm_font_bitmap_installed() == &pack);
}

static void test_sizes(void) {
    static const int enums[] = {8, 0, 16};
    int slot, rounded, ascent, descent, leading, key;
    for (slot = 0; slot < 3; ++slot) {
        const vkvm_font_bitmap_profile *p = &profiles[slot];
        key = javacall_font_resolve_size(enums[slot], 0, &rounded);
        assert(rounded == enums[slot] && key == p->native_size);
        assert(javacall_font_get_info(0, 0, key, &ascent, &descent, &leading) == JAVACALL_OK);
        assert(ascent == p->strike->ascent * p->scale);
        assert(descent == 2 * p->scale);
        assert(ascent + descent + leading == p->line_height);
        assert(javacall_font_resolve_size(p->line_height, 1, &rounded) == key);
        assert(rounded == enums[slot]);
    }
    assert(javacall_font_resolve_size(INT_MIN, 1, &rounded) == profiles[0].native_size);
    assert(rounded == 8);
    assert(javacall_font_resolve_size(INT_MAX, 1, &rounded) == profiles[2].native_size);
    assert(rounded == 16);
    assert(vkvm_font_bitmap_resolve((profiles[0].line_height + profiles[1].line_height) / 2,
                                  &rounded) == &profiles[0]);
}

static void test_pixels(void) {
    unsigned char buf[256];
    vkvm_glyph g;
    int slot, style;
    for (slot = 0; slot < 3; ++slot) {
        const vkvm_font_bitmap_profile *p = &profiles[slot];
        int base_width = p->strike->width * p->scale;
        int height = p->strike->height * p->scale;
        int shear = (height - 1) / 4;
        for (style = 0; style < 8; ++style) {
            int extra = ((style & 1) ? 1 : 0) + ((style & 2) ? shear : 0);
            assert(vkvm_font_bitmap_lookup(p, 0x1234, style, &g, buf, sizeof(buf)));
            assert(g.width == base_width + extra && g.advance == g.width && g.height == height);
            /* Source point is x=1,y=0. Scaling must preserve each subpixel. */
            assert(pixel(&g, p->scale + ((style & 2) ? shear : 0), 0));
            if (style & 1)
                assert(pixel(&g, p->scale + ((style & 2) ? shear : 0) + p->scale, 0));
            if (p->scale == 2) assert(pixel(&g, 2 + ((style & 2) ? (height - 2) / 4 : 0), 1));
            if (style & 4) assert(pixel(&g, 0, p->strike->ascent * p->scale));
            assert(vkvm_font_bitmap_lookup(p, 'A', style, &g, buf, sizeof(buf)));
            assert(g.advance == p->strike->half_advance * p->scale + extra);
            assert(vkvm_font_bitmap_lookup(p, 0xff61, 0, &g, buf, sizeof(buf)));
            assert(pixel(&g, 2 * p->scale, 2 * p->scale));
        }
        assert(vkvm_font_bitmap_lookup(p, 0x4567, 0, &g, buf, sizeof(buf)));
        assert(pixel(&g, base_width - 1, height - 1));
        assert(vkvm_font_bitmap_lookup(p, 0xe000, 0, &g, buf, sizeof(buf)));
        assert(pixel(&g, 0, 0) && pixel(&g, base_width - 1, height - 1));
        assert(!pixel(&g, base_width / 2, height / 2));
        assert(!vkvm_font_bitmap_lookup(p, 0x1234, 0, &g, buf, 1));
        assert(vkvm_font_bitmap_lookup(p, ' ', 0, &g, buf, sizeof(buf)));
        { int i; for (i = 0; i < g.bytes_per_row * g.height; ++i) assert(buf[i] == 0); }
    }
}

static void test_queries_and_clip(void) {
    unsigned short target[MAX_PIXELS + 2], expected[MAX_PIXELS];
    static const javacall_utf16 text[] = {0x1234, 'A', 0xff61, 0xe000, ' '};
    int slot, style, x, y, i, ascent, descent, leading;
    for (slot = 0; slot < 3; ++slot) for (style = 0; style < 8; ++style) {
        const vkvm_font_bitmap_profile *p = &profiles[slot];
        int pen = -2;
        int extra = ((style & 1) ? 1 : 0) + ((style & 2) ? (p->strike->height * p->scale - 1) / 4 : 0);
        int width = (p->strike->full_advance * 2 + p->strike->half_advance * 3) * p->scale + 5 * extra;
        assert(javacall_font_get_width(0, style, p->native_size, text, 5) == width);
        assert(javacall_font_get_width(0, style, p->native_size, text, 0) == 0);
        assert(javacall_font_set_font(0, style, p->native_size) == JAVACALL_OK);
        /* Other font queries must not replace the pending draw descriptor or style. */
        javacall_font_get_info(0, 7, profiles[(slot + 1) % 3].native_size, &ascent, &descent, &leading);
        javacall_font_get_width(0, 0, profiles[(slot + 2) % 3].native_size, text, 5);
        for (i = 0; i < MAX_PIXELS + 2; ++i) target[i] = 0x1234;
        for (i = 0; i < MAX_PIXELS; ++i) expected[i] = 0x1234;
        /* Build the destination reference from individually verified glyph views. */
        for (i = 0; i < 5; ++i) {
            unsigned char scratch[256]; vkvm_glyph g;
            assert(vkvm_font_bitmap_lookup(p, text[i], style, &g, scratch, sizeof(scratch)));
            for (y = 0; y < g.height; ++y) for (x = 0; x < g.width; ++x) {
                int px = pen + x, py = 1 + y;
                if (px >= 3 && px < 61 && py >= 2 && py < 35 && pixel(&g, x, y))
                    expected[py * 64 + px] = 0xffff;
            }
            pen += g.advance;
        }
        assert(javacall_font_draw(0xffff, 3, 2, 61, 35, &target[1], 64, 64, -2, 1, text, 5) == JAVACALL_OK);
        assert(target[0] == 0x1234 && target[MAX_PIXELS + 1] == 0x1234);
        assert(!memcmp(&target[1], expected, sizeof(expected)));
    }
}

static int legacy_glyph(unsigned int cp, vkvm_glyph *g, void *user) {
    static const unsigned char bit = 0x80;
    (void)cp; (void)user;
    memset(g, 0, sizeof(*g)); g->bits = &bit; g->width = 1; g->height = 1;
    g->bytes_per_row = 1; g->advance = 3;
    return 1;
}

int main(void) {
    int which, rounded;
    static const javacall_utf16 text[] = {'A', 'A'};
    prepare();
    for (which = 0; which < 3; ++which) {
        install_profile(which); test_sizes(); test_pixels(); test_queries_and_clip();
    }
    vkvm_set_glyph_source(legacy_glyph, NULL);
    assert(!vkvm_font_japanese_enabled());
    assert(javacall_font_get_width(0, 0, 12, text, 2) == 6);
    assert(javacall_font_resolve_size(0, 0, &rounded) == 12 && rounded == 0);
    assert(javacall_font_resolve_size(8, 0, &rounded) == 8 && rounded == 8);
    assert(javacall_font_resolve_size(16, 0, &rounded) == 16 && rounded == 16);
    assert(javacall_font_resolve_size(14, 1, &rounded) == 14 && rounded == 0);
    vkvm_set_glyph_source(NULL, NULL);
    assert(javacall_font_set_font(0, 0, 12) == JAVACALL_FAIL);
    pack.profile_count = 0; vkvm_font_install_bitmap(&pack);
    assert(!vkvm_font_japanese_enabled());
    puts("Japanese bitmap: native sizes, scaled baselines, halfwidth, styles, clip, state and legacy PASS");
    return 0;
}
