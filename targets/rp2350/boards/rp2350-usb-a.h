/*
 * Waveshare RP2350-USB-A.
 *
 * RP2350A, 2MB flash, GP0..GP10 and GP26..GP29 on the headers -- fifteen pins -- plus a
 * WS2812 on GP16 that is not on the castellations. GP12/GP13 belong to the on-board
 * USB-A host port and must not be touched.
 *
 * VERIFIED ON HARDWARE (2026-08-26): boots, installs a suite, runs a MIDlet on an
 * ILI9341 at 23.4fps, reads five keys.
 *
 * The pin budget here is the tightest of any board in this tree, and two facts drive it:
 * SPI0's signals are only available on particular pins (SCK on GP2 or GP6, TX on GP3 or
 * GP7), and one key per pin, because a matrix without diodes reports a fourth key nobody
 * pressed when three are held -- which an action game does constantly.
 *
 * After the display and five keys, GP28 and GP29 are all that is left. They are spoken
 * for twice over: as soft keys, which MIDP's application manager needs for its menus, and
 * as an SD card's chip select. Both cannot happen without giving up UART0 (see
 * boards/README.md).
 */

#ifndef VKVM_BOARD_RP2350_USB_A_H
#define VKVM_BOARD_RP2350_USB_A_H

#define VKVM_BOARD_NAME     "Waveshare RP2350-USB-A"

/* ---- display: SPI0 ---------------------------------------------------------------- */
/* No MISO. Nothing reads the panel back, and leaving it out is what makes room for the
 * keys: SPI0's RX is only on GP0 or GP4, and GP0 is half of the UART that stays free. */
#define VKVM_LCD_SPI        spi0
#define VKVM_PIN_LCD_SCK    2       /* SPI0 SCK -- only GP2 or GP6 */
#define VKVM_PIN_LCD_MOSI   3       /* SPI0 TX  -- only GP3 or GP7 */
#define VKVM_PIN_LCD_DC     4
#define VKVM_PIN_LCD_CS     5
#define VKVM_PIN_LCD_RST    6
#define VKVM_PIN_LCD_BL     7       /* PWM, so the backlight can be dimmed */

/* ---- keys: one pin each, switch to ground, internal pull-up ----------------------- */
#define VKVM_PIN_KEY_UP     8
#define VKVM_PIN_KEY_DOWN   9
#define VKVM_PIN_KEY_LEFT   10
#define VKVM_PIN_KEY_RIGHT  26
#define VKVM_PIN_KEY_FIRE   27

/* Reserved, not connected. Wiring these is what the application manager waits on. */
#define VKVM_PIN_KEY_SOFT1  28
#define VKVM_PIN_KEY_SOFT2  29

/* ---- status light ---------------------------------------------------------------- */
#define VKVM_LED_KIND       VKVM_LED_WS2812
#define VKVM_PIN_LED        16

/*
 * How much of the chip the VM takes.
 *
 * Per board, because these differ by four times in flash and not at all in SRAM, and the
 * pool is the one number that has to fit in the SRAM everything else also lives in. The
 * pool is the heap plus 32KB: measured across sixteen MIDlets, MIDP needs that much beyond
 * the heap itself.
 *
 * Previously written into main.c as "HeapCapacity256K" and 294912, which was correct for
 * the one board that existed.
 *//*
 * 256KB and 288KB: exactly what main.c hardcoded before board files carried these, so this
 * board's build is unchanged. It is also the ceiling here -- 288 pool + 113 static and
 * stack + 77 framebuffer is 478 of 520KB.
 */
/*
 * GUARDED, so that -DVKVM_HEAP_KB on the command line actually wins.
 *
 * Without the #ifndef the board header REDEFINES whatever the build passed, and the only
 * sign is a "VKVM_HEAP_KB redefined" warning in a log nobody reads. An image built to test
 * a 288KB pool then runs a 240KB one and reports the answer to a question that was never
 * asked -- which is exactly what happened while measuring StarRaid.
 *
 * rp2350b-mini-a.h had this right and the others did not.
 */
#ifndef VKVM_HEAP_KB
#define VKVM_HEAP_KB        256
#endif
#ifndef VKVM_POOL_KB
#define VKVM_POOL_KB        288
#endif

/* ---- what this board does not have ------------------------------------------------ */
#define VKVM_HAS_SD         0
#define VKVM_HAS_PSRAM      0

/* GP0/GP1 are UART0, kept free: the only way to get a log out of a board whose USB has
 * stopped answering. An SD card would have to take GP0 for MISO. */

#endif /* VKVM_BOARD_RP2350_USB_A_H */
