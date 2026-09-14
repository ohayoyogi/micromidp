/*
 * Text on the panel before there is a MIDlet to put it there.
 *
 * WHY THIS EXISTS
 *
 * Installing the suites takes a while -- one VM session per jar, several seconds each --
 * and until now the board said nothing about it. The LED breathes yellow and the serial
 * port has the detail, but a board on a desk with no cable attached is a dark screen for
 * half a minute, and a dark screen is what a hang looks like too.
 *
 * That is the same requirement this project keeps rediscovering: a diagnostic that only
 * exists in a log cannot be read by whoever is holding the hardware, and "still working"
 * has to be distinguishable from "stopped" WITHOUT a serial cable.
 *
 * HOW IT DRAWS
 *
 * vkvm_font_draw_ascii() from the port layer, which carries a compiled-in 8x16 ASCII font
 * for exactly this -- overlays that exist before MIDP does and therefore cannot use MIDP's
 * text drawing. See javacall/implementation/common/vkvm_font.h.
 *
 * The buffer is one band the height of a few lines rather than a whole screen, because a
 * whole screen is 115KB at 240x240 and this runs before the VM has its frame buffer. The
 * band is presented as its own small "frame", which vkvm_lcd_present centres.
 *
 * IF THERE IS NO GLYPH SOURCE, the text is skipped and the progress bar is still drawn.
 * The font header says to do this rather than show an empty screen, and a bar that moves
 * answers the only question that really matters here.
 */

#include "vkvm_splash.h"

#include "vkvm_font.h"
#include "vkvm_lcd.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/*
 * Where the band comes from. PSRAM on a board that has it -- there are megabytes of it and
 * this is read by the CPU, not by any DMA -- and plain malloc otherwise, which on a board
 * without PSRAM is the same heap either way.
 */
#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
static void *vkvm_splash_alloc(size_t n) {
    void *p = heap_caps_malloc(n, MALLOC_CAP_SPIRAM);
    return (p != NULL) ? p : malloc(n);
}
static void vkvm_splash_free(void *p) { heap_caps_free(p); }
#else
static void *vkvm_splash_alloc(size_t n) { return malloc(n); }
static void vkvm_splash_free(void *p)    { free(p); }
#endif

#ifndef SCREEN_W
#define SCREEN_W 240
#endif

#define GLYPH_H     16
#define LINES        4
#define BAR_H        10
#define BAND_H      (LINES * GLYPH_H + BAR_H + 8)

/* RGB565. Dark, so that a board that never gets past this is obviously not a MIDlet. */
#define COL_BG      0x0000
#define COL_TEXT    0xFFFF
#define COL_DIM     0x8410
#define COL_BAR     0x07E0
#define COL_BAR_BG  0x2104

/*
 * ALLOCATED, NOT STATIC, AND GIVEN BACK.
 *
 * As a static array this was 39,360 bytes of INTERNAL RAM held for the life of the board
 * -- measured in the .elf as the largest single object after the romized image -- for a
 * screen that is shown once, during install, and never again.
 *
 * That is not merely wasteful. On the ESP32-S3 the panel's staging buffer wants a whole
 * frame of internal DMA memory (150KB at 240x320) and falls back to PSRAM when it cannot
 * have it, and PSRAM is where the transfer path breaks. Taking 39KB out of internal RAM is
 * enough to push that allocation over, and the failure appears as a display fault with
 * nothing to connect it back to a progress screen.
 *
 * So it comes from PSRAM -- vkvm_lcd_present copies out of it, so it needs no DMA
 * property of its own -- and it is freed when the screen is done with.
 */
static uint16_t *band;
static int       active;

static void fill(int y0, int y1, uint16_t colour) {
    int i;

    if (band == NULL) {
        return;
    }

    if (y0 < 0)      { y0 = 0; }
    if (y1 > BAND_H) { y1 = BAND_H; }
    for (i = y0 * SCREEN_W; i < y1 * SCREEN_W; i++) {
        band[i] = colour;
    }
}

static void push(void) {
    if (band != NULL) {
        vkvm_lcd_present(band, SCREEN_W, BAND_H, 0, BAND_H - 1, NULL);
    }
}

void vkvm_splash_begin(void) {
    if (band == NULL) {
        band = vkvm_splash_alloc((size_t) SCREEN_W * BAND_H * sizeof(uint16_t));
    }
    active = 1;
    fill(0, BAND_H, COL_BG);
    push();
}

void vkvm_splash_line(int line, const char *text) {
    int y;

    if (!active || band == NULL || line < 0 || line >= LINES || text == NULL) {
        return;
    }
    y = line * GLYPH_H;
    fill(y, y + GLYPH_H, COL_BG);
    vkvm_font_draw_ascii(band, SCREEN_W, BAND_H, 2, y,
                         (line == 0) ? COL_TEXT : COL_DIM, text);
    push();
}

/*
 * The bar, which is the part that has to keep moving.
 *
 * Drawn even when done and total make no sense, because a bar that is present and stuck is
 * a different report from a screen that is blank -- and the second one is the one nobody
 * can act on.
 */
void vkvm_splash_progress(int done, int total) {
    int y = LINES * GLYPH_H + 4;
    int w, i, row;

    if (!active || band == NULL) {
        return;
    }
    if (total <= 0) { total = 1; }
    if (done < 0)   { done = 0; }
    if (done > total) { done = total; }

    w = (SCREEN_W - 8) * done / total;
    fill(y, y + BAR_H, COL_BG);
    for (row = y + 1; row < y + BAR_H - 1; row++) {
        for (i = 4; i < SCREEN_W - 4; i++) {
            band[row * SCREEN_W + i] = (i - 4 < w) ? COL_BAR : COL_BAR_BG;
        }
    }
    push();
}

void vkvm_splash_end(void) {
    if (active) {
        active = 0;
        vkvm_lcd_clear(COL_BG);
    }
    if (band != NULL) {
        vkvm_splash_free(band);
        band = NULL;
    }
}
