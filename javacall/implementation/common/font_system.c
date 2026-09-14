/*
 * "The system font", on a machine that has none.
 *
 * Most of the targets here have no font of their own to open: an RP2350 and an ESP32-S3
 * have whatever is compiled in and nothing else. So this is the default, and a machine
 * with a real system font -- the PS Vita, through ScePvf -- overrides these by supplying
 * its own definitions, which the linker prefers over the weak ones below.
 *
 * These three used to live at the bottom of font_scepvf.c behind #else, which is why that
 * file was compiled into every build including the ones that can never call ScePvf. The
 * two halves were doing unrelated jobs.
 */

#include "vkvm_font.h"

#include <stddef.h>

/*
 * Zero leaves whatever else was installed in place -- on a desktop that is the Unifont
 * loader, if one was configured -- so a caller can try both without knowing which machine
 * it is on.
 */
__attribute__((weak)) int vkvm_font_load_system(void) {
    return 0;
}

/* No scalable font here; the size is whatever the bitmaps are. */
__attribute__((weak)) void vkvm_font_set_size(int px) {
    (void) px;
}

/* Unifont and the built-in ASCII font are both 16 tall with the baseline at 14. */
__attribute__((weak)) void vkvm_font_metrics(int *height, int *ascent, int *descent) {
    if (height  != NULL) { *height  = 16; }
    if (ascent  != NULL) { *ascent  = 14; }
    if (descent != NULL) { *descent = 2;  }
}
