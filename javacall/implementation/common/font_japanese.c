/* microMIDP: immutable native bitmap strikes, registered before Font metrics are cached. */
#include "vkvm_font_bitmap.h"
#include <javacall_font.h>
#include <limits.h>
#include <string.h>

static const vkvm_font_bitmap_pack *installed;

void vkvm_font_install_bitmap(const vkvm_font_bitmap_pack *pack) {
    size_t i;
    installed = NULL;
    if (!pack) return;
    if (!pack->profiles || pack->profile_count != 3 || pack->count > 65536) return;
    if (pack->count && (!pack->codepoints || !pack->full_index)) return;
    for (i = 0; i < pack->count; ++i) {
        if ((i && pack->codepoints[i - 1] >= pack->codepoints[i]) ||
            pack->full_index[i] >= pack->count) return;
    }
    for (i = 0; i < 3; ++i) {
        const vkvm_font_bitmap_profile *p = &pack->profiles[i];
        const vkvm_font_bitmap_strike *s = p->strike;
        if (!s || (p->scale != 1 && p->scale != 2) || p->native_size <= 0 ||
            p->line_height <= 0 || p->line_height > 32 ||
            s->width <= 0 || s->width > 32 || s->height <= 0 || s->height > 32 ||
            s->ascent < 0 || s->descent < 0 || s->ascent + s->descent > s->height ||
            s->height * p->scale > p->line_height ||
            s->full_advance != s->width || s->half_advance <= 0 ||
            s->half_advance > s->width ||
            s->full_stride < (s->width + 7) / 8 ||
            s->half_stride < (s->half_advance + 7) / 8 ||
            !s->half_bits || !s->kana_bits || s->kana_count != 63 ||
            (pack->count && !s->full_bits)) return;
        if (i && (pack->profiles[i - 1].native_size >= p->native_size ||
                  pack->profiles[i - 1].line_height >= p->line_height)) return;
    }
    installed = pack;
}

const vkvm_font_bitmap_pack *vkvm_font_bitmap_installed(void) { return installed; }

/* OEM pixels compare line heights. A smaller size wins exact ties. */
const vkvm_font_bitmap_profile *vkvm_font_bitmap_resolve(int requested, int *rounded) {
    size_t i, best = 0;
    long long best_distance = LLONG_MAX;
    if (!installed) return NULL;
    for (i = 0; i < 3; ++i) {
        long long delta = (long long) installed->profiles[i].line_height - requested;
        if (delta < 0) delta = -delta;
        if (delta < best_distance) { best = i; best_distance = delta; }
    }
    if (rounded) *rounded = best == 0 ? 8 : best == 2 ? 16 : 0;
    return &installed->profiles[best];
}

/* Native Font peers carry exact descriptor keys, not new OEM requests. */
const vkvm_font_bitmap_profile *vkvm_font_bitmap_find(int key) {
    size_t i;
    if (!installed) return NULL;
    for (i = 0; i < 3; ++i)
        if (installed->profiles[i].native_size == key) return &installed->profiles[i];
    return vkvm_font_bitmap_resolve(key, NULL);
}

static int is_halfwidth(unsigned int cp) {
    return (cp >= 0x20 && cp <= 0x7e) || (cp >= 0xff61 && cp <= 0xff9f);
}

static int style_extra(const vkvm_font_bitmap_profile *p, int style) {
    return ((style & JAVACALL_FONT_STYLE_ITALIC) ? (p->strike->height * p->scale - 1) / 4 : 0)
         + ((style & JAVACALL_FONT_STYLE_BOLD) ? 1 : 0);
}

int vkvm_font_bitmap_advance(const vkvm_font_bitmap_profile *p,
                             unsigned int cp, int style) {
    if (!p) return 0;
    return (is_halfwidth(cp) ? p->strike->half_advance : p->strike->full_advance)
         * p->scale + style_extra(p, style);
}

static int source_bit(const unsigned char *bits, int pitch, int x, int y) {
    return (bits[y * pitch + (x >> 3)] & (0x80 >> (x & 7))) != 0;
}

static void put_bit(unsigned char *bits, int pitch, int x, int y) {
    bits[y * pitch + (x >> 3)] |= (unsigned char) (0x80 >> (x & 7));
}

int vkvm_font_bitmap_lookup(const vkvm_font_bitmap_profile *p,
                            unsigned int cp, int style, vkvm_glyph *out,
                            unsigned char *scratch, size_t capacity) {
    const vkvm_font_bitmap_strike *s;
    const unsigned char *source = NULL;
    int half, sw, sh, source_pitch, scale, width, height, pitch, x, y;
    if (!installed || !p || !p->strike || !out || !scratch) return 0;
    s = p->strike;
    half = is_halfwidth(cp);
    sw = half ? s->half_advance : s->width;
    sh = s->height;
    source_pitch = half ? s->half_stride : s->full_stride;
    if (cp >= 0x20 && cp <= 0x7e) {
        source = s->half_bits + (cp - 0x20) * (size_t) sh * source_pitch;
    } else if (cp >= 0xff61 && cp <= 0xff9f) {
        source = s->kana_bits + (cp - 0xff61) * (size_t) sh * source_pitch;
    } else {
        size_t lo = 0, hi = installed->count;
        while (lo < hi) {
            size_t mid = lo + (hi - lo) / 2;
            if (installed->codepoints[mid] < cp) lo = mid + 1; else hi = mid;
        }
        if (lo < installed->count && installed->codepoints[lo] == cp)
            source = s->full_bits + installed->full_index[lo] * (size_t) sh * source_pitch;
    }
    scale = p->scale;
    width = vkvm_font_bitmap_advance(p, cp, style);
    height = sh * scale;
    pitch = (width + 7) / 8;
    if ((size_t) pitch * height > capacity) return 0;
    memset(scratch, 0, (size_t) pitch * height);
    for (y = 0; y < height; ++y) {
        int shear = (style & JAVACALL_FONT_STYLE_ITALIC) ? (height - 1 - y) / 4 : 0;
        for (x = 0; x < sw * scale; ++x) {
            int sx = x / scale, sy = y / scale;
            int on = source ? source_bit(source, source_pitch, sx, sy)
                            : sx == 0 || sx == sw - 1 || sy == 0 || sy == sh - 1;
            if (on) {
                put_bit(scratch, pitch, x + shear, y);
                if (style & JAVACALL_FONT_STYLE_BOLD)
                    put_bit(scratch, pitch, x + shear + 1, y);
            }
        }
        if ((style & JAVACALL_FONT_STYLE_UNDERLINE) &&
            y >= s->ascent * scale && y < (s->ascent + 1) * scale)
            for (x = 0; x < width; ++x) put_bit(scratch, pitch, x, y);
    }
    out->bits = scratch;
    out->width = width;
    out->height = height;
    out->bytes_per_row = pitch;
    out->advance = width;
    out->coverage = NULL;
    out->cov_pitch = 0;
    return 1;
}

int vkvm_font_load_japanese(const char *profile) {
    const vkvm_font_bitmap_pack *pack;
    if (!profile || !*profile || !strcmp(profile, "legacy")) {
        vkvm_font_install_bitmap(NULL);
        return 0;
    }
    if (strcmp(profile, "compact") && strcmp(profile, "standard") && strcmp(profile, "roomy")) {
        vkvm_font_install_bitmap(NULL);
        return 0;
    }
    pack = vkvm_font_japanese_default_pack(profile);
    if (!pack || !pack->name || strcmp(pack->name, profile)) {
        vkvm_font_install_bitmap(NULL);
        return 0;
    }
    vkvm_font_install_bitmap(pack);
    return installed != NULL;
}

int vkvm_font_japanese_enabled(void) { return installed != NULL; }

void vkvm_font_japanese_metrics(int *height, int *ascent, int *descent) {
    if (installed) {
        const vkvm_font_bitmap_profile *p = &installed->profiles[1];
        if (height) *height = p->line_height;
        if (ascent) *ascent = p->strike->ascent * p->scale;
        if (descent) *descent = p->strike->descent * p->scale;
    }
}
