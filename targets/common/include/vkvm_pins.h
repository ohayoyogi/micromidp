/*
 * The board's pin assignment and capabilities.
 *
 * This file no longer contains any -- it selects a board and then checks that the board
 * said everything it had to. The definitions live in targets/<target>/boards/<name>.h and
 * the build picks one with VKVM_BOARD; see that directory's README.
 *
 * It is shared by every target, because what a board has to declare does not depend on
 * which chip it is built around. Only the values do.
 *
 * WHY A BOARD IS A SEPARATE IDEA FROM A TARGET
 *
 * "RP2350" names a chip and a toolchain. It does not say how many pins reach the outside
 * (15 on the verified board, 48 on an RP2350B), how much flash there is (2MB or 16MB),
 * whether the status light is a WS2812 or an ordinary LED, or whether an SD socket
 * exists. Those differences do not change a single line of the VM or of javacall/ -- they
 * change this one header and the drivers that read it.
 *
 * WHAT THIS FILE ENFORCES
 *
 * That a board declares its capabilities, and that a declared capability is one something
 * implements. A board claiming SD support that nothing can drive should fail to compile,
 * loudly, rather than produce firmware that finds out on the device -- which on a board
 * with no screen output yet is the most expensive place to find anything out.
 */

#ifndef VKVM_PINS_H
#define VKVM_PINS_H

/* Kinds of status light, named before the board header is read so it can pick one. */
#define VKVM_LED_NONE       0
#define VKVM_LED_WS2812     1
#define VKVM_LED_GPIO       2
/*
 * Three ordinary GPIO, one per colour, through current-limiting resistors -- not a WS2812
 * with its single data line. Needs VKVM_PIN_LED_R/G/B instead of VKVM_PIN_LED, and
 * VKVM_LED_ACTIVE_LOW when the common pin goes to 3V3, which is the usual arrangement.
 */
#define VKVM_LED_RGB_GPIO   3

#ifndef VKVM_BOARD_HEADER
#error "VKVM_BOARD_HEADER is not set. The build defines it from -DVKVM_BOARD=<name>; \
see targets/rp2350/boards/README.md."
#endif

#include VKVM_BOARD_HEADER

/*
 * Everything a board must say. Missing entries are named one at a time rather than as a
 * pile of undefined-identifier errors from whichever driver happened to compile first.
 */
#ifndef VKVM_BOARD_NAME
#error "board header does not define VKVM_BOARD_NAME"
#endif
/*
 * How the display's SPI peripheral is named, which is the one thing the two targets spell
 * differently: the Pico SDK takes an instance pointer (VKVM_LCD_SPI = spi0), ESP-IDF takes
 * a host enum (VKVM_LCD_SPI_HOST = SPI2_HOST). Either satisfies this; the driver for that
 * target uses the one it understands.
 */
#if !defined(VKVM_LCD_SPI) && !defined(VKVM_LCD_SPI_HOST)
#error "board header defines neither VKVM_LCD_SPI nor VKVM_LCD_SPI_HOST"
#endif
#ifndef VKVM_PIN_LCD_SCK
#error "board header does not define VKVM_PIN_LCD_SCK"
#endif
#ifndef VKVM_PIN_LCD_MOSI
#error "board header does not define VKVM_PIN_LCD_MOSI"
#endif
#ifndef VKVM_PIN_LCD_DC
#error "board header does not define VKVM_PIN_LCD_DC"
#endif
#ifndef VKVM_PIN_LCD_CS
#error "board header does not define VKVM_PIN_LCD_CS"
#endif
#ifndef VKVM_PIN_LCD_RST
#error "board header does not define VKVM_PIN_LCD_RST"
#endif
/*
 * VKVM_PIN_LCD_BL is optional, unlike everything above it.
 *
 * A backlight can be tied to 3V3, and on a board short of pins that is the first thing to
 * give up: nothing here dims or blanks the panel. Drivers must therefore guard their use
 * of it rather than assume it exists.
 */

#ifndef VKVM_PIN_KEY_UP
#error "board header does not define VKVM_PIN_KEY_UP"
#endif
#ifndef VKVM_PIN_KEY_DOWN
#error "board header does not define VKVM_PIN_KEY_DOWN"
#endif
#ifndef VKVM_PIN_KEY_LEFT
#error "board header does not define VKVM_PIN_KEY_LEFT"
#endif
#ifndef VKVM_PIN_KEY_RIGHT
#error "board header does not define VKVM_PIN_KEY_RIGHT"
#endif
#ifndef VKVM_PIN_KEY_FIRE
#error "board header does not define VKVM_PIN_KEY_FIRE"
#endif

#ifndef VKVM_LED_KIND
#error "board header does not define VKVM_LED_KIND (VKVM_LED_NONE/WS2812/GPIO/RGB_GPIO)"
#endif
#if VKVM_LED_KIND == VKVM_LED_RGB_GPIO
#if !defined(VKVM_PIN_LED_R) || !defined(VKVM_PIN_LED_G) || !defined(VKVM_PIN_LED_B)
#error "VKVM_LED_RGB_GPIO needs VKVM_PIN_LED_R, _G and _B"
#endif
#elif VKVM_LED_KIND != VKVM_LED_NONE && !defined(VKVM_PIN_LED)
#error "board header sets VKVM_LED_KIND but not VKVM_PIN_LED"
#endif

#ifndef VKVM_HAS_SD
#error "board header does not define VKVM_HAS_SD (0 or 1)"
#endif
/*
 * Audio is optional and defaults to absent, unlike the display and keys. A board file
 * that predates the amplifier should keep building -- rule 6 in docs/AUDIO.md.
 */
#ifndef VKVM_HAS_AUDIO
#define VKVM_HAS_AUDIO 0
#endif
#if VKVM_HAS_AUDIO && !defined(VKVM_PIN_I2S_BCLK)
#error "VKVM_HAS_AUDIO is 1 but the board header does not say which pins carry I2S"
#endif

#ifndef VKVM_HAS_PSRAM
#error "board header does not define VKVM_HAS_PSRAM (0 or 1)"
#endif

/*
 * Capabilities that are declared but not implemented.
 *
 * These are deliberate build failures, not oversights. Each says what is missing and
 * where it would go, so that adding a board is a complete piece of work rather than one
 * that appears to succeed and then does nothing on the device.
 */
#if VKVM_HAS_SD
#  if !defined(VKVM_SD_SPI) || !defined(VKVM_PIN_SD_SCK) || \
      !defined(VKVM_PIN_SD_MOSI) || !defined(VKVM_PIN_SD_MISO) || !defined(VKVM_PIN_SD_CS)
#    error "VKVM_HAS_SD is 1 but the board does not give all of VKVM_SD_SPI, \
VKVM_PIN_SD_{SCK,MOSI,MISO,CS}. MISO is not optional -- an SD card answers its own \
initialisation on it."
#  endif
#  ifndef VKVM_SD_DRIVER_PRESENT
#    error "VKVM_HAS_SD is 1 but no SD driver is built. Nothing implements it yet: the \
storage layer is targets/rp2350/src/lfs_flash.c, which puts littlefs on internal flash \
and supplies the seventeen POSIX calls javacall/ needs. An SD build wants FatFs in the \
same place so a PC can read the card. Set VKVM_HAS_SD to 0 until then."
#  endif
#endif

/*
 * PSRAM, where the platform already does it.
 *
 * ESP-IDF brings PSRAM up during startup when CONFIG_SPIRAM is set, and hands it to the
 * ordinary allocator -- there is nothing for this tree to implement, so a board on that
 * platform may declare it. The Pico SDK does not: it knows some boards' PSRAM chip select
 * and ships no initialisation, so an RP2350 board declaring PSRAM still has to say who
 * configures the QMI window.
 *
 * The check below is therefore about whether anything answers, not about whether the
 * board has the part soldered on.
 */
/* ESP-IDF does not force-include sdkconfig.h; it only puts it on the include path, so
 * CONFIG_SPIRAM is invisible until asked for. */
#if defined(ESP_PLATFORM)
#  include "sdkconfig.h"
#  if defined(CONFIG_SPIRAM)
#    define VKVM_PSRAM_DRIVER_PRESENT 1
#  endif
#endif

/*
 * On the RP2350 this project supplies the bring-up itself, in targets/rp2350/src/psram.c,
 * and the board must say which pin the chip select is on -- the SDK has no notion of it.
 *
 * This clause is new. Until 2026-08-31 the answer here was "nothing brings PSRAM up on
 * this platform", and the error below said so, correctly. It is worth leaving the shape of
 * the check alone rather than deleting it: what it tests is whether anything answers, not
 * whether the part is soldered on, and that is still the useful question for the next
 * board.
 */
#if defined(PICO_RP2350) && defined(VKVM_PIN_PSRAM_CS)
#  define VKVM_PSRAM_DRIVER_PRESENT 1
#endif

#if VKVM_HAS_PSRAM
#  ifndef VKVM_PSRAM_DRIVER_PRESENT
#    error "VKVM_HAS_PSRAM is 1 but nothing on this platform brings PSRAM up. ESP-IDF \
does it for you when CONFIG_SPIRAM is set. On an RP2350 this tree brings it up itself, and \
needs VKVM_PIN_PSRAM_CS from the board header to know where. Otherwise set VKVM_HAS_PSRAM \
to 0 until something does it."
#  endif
#endif

#endif /* VKVM_PINS_H */
