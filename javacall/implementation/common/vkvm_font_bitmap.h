/*
 * Shared contract for generated 1bpp bitmap fonts.
 *
 * The generated data is immutable.  A profile has one descriptor per exposed
 * native size; callers select a descriptor for each query and never change
 * the installed draw descriptor.  This is deliberately separate from the
 * historical vkvm_glyph_fn API so legacy Unifont/ScePvf users keep working.
 */
#ifndef VKVM_FONT_BITMAP_H
#define VKVM_FONT_BITMAP_H

#include <stddef.h>
#include "vkvm_font.h"

typedef struct {
    int width, height, ascent, descent;
    int full_advance, half_advance;
    int full_stride, half_stride;
    const unsigned char *full_bits;
    const unsigned char *half_bits;
    const unsigned char *kana_bits;
    size_t kana_count;
} vkvm_font_bitmap_strike;

typedef struct {
    int native_size;                 /* exact native-peer key, e.g. 10 for compact small */
    int line_height;
    const vkvm_font_bitmap_strike *strike;
    int scale;                       /* integer pixel scale, currently 1 or 2 */
} vkvm_font_bitmap_profile;

typedef struct {
    const unsigned short *codepoints; /* sorted BMP keys */
    size_t count;
    const unsigned short *full_index; /* ordinal into strikes' full_bits */
    const vkvm_font_bitmap_profile *profiles;
    size_t profile_count;
    const char *name;
} vkvm_font_bitmap_pack;

/* Install a read-only pack before VM startup.  The caller retains ownership. */
void vkvm_font_install_bitmap(const vkvm_font_bitmap_pack *pack);
const vkvm_font_bitmap_pack *vkvm_font_bitmap_installed(void);
/* Build-selected provider; a legacy build returns NULL without linking glyph data. */
const vkvm_font_bitmap_pack *vkvm_font_japanese_default_pack(const char *profile);

/* Resolve without changing draw state.  Returns zero if no profile exists. */
const vkvm_font_bitmap_profile *vkvm_font_bitmap_resolve(int requested,
                                                         int *rounded);
const vkvm_font_bitmap_profile *vkvm_font_bitmap_find(int key);
int vkvm_font_bitmap_advance(const vkvm_font_bitmap_profile *profile,
                             unsigned int codepoint, int style);

/* Produce a bounded glyph view for one query.  `scratch` is caller-owned. */
int vkvm_font_bitmap_lookup(const vkvm_font_bitmap_profile *profile,
                            unsigned int codepoint, int style,
                            vkvm_glyph *out, unsigned char *scratch,
                            size_t scratch_size);

#endif
