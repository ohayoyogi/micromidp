#include "font_japanese_pack.h"

#ifdef VKVM_JAPANESE_FONT_HEADER
#include VKVM_JAPANESE_FONT_HEADER
#endif

const vkvm_font_bitmap_pack *vkvm_font_japanese_default_pack(const char *profile) {
#ifdef VKVM_JAPANESE_FONT_HEADER
    (void)profile;
    return &vkvm_japanese_font;
#else
    (void)profile;
    return NULL;
#endif
}
