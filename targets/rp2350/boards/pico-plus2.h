/*
 * Pimoroni Pico Plus 2 -- RP2350B, 16MB flash, 8MB PSRAM, 48 GPIO.
 *
 * NOT VERIFIED. No board of this kind has been near this code. Everything below is read
 * off the SDK's board header (pimoroni_pico_plus2_rp2350.h) and the RP2350 pin tables,
 * not measured. A first boot is a bring-up, not a regression test.
 *
 * WHY IT EXISTS
 *
 * It is the answer to the verified board's two shortages, and it is here mainly to keep
 * the board mechanism honest -- a selection mechanism with one option proves nothing.
 *
 *   48 GPIO      SD and soft keys stop competing. Both fit, with UART0 kept.
 *   16MB flash   the 24KB of headroom on a 2MB part stops being a design constraint.
 *   8MB PSRAM    not usable yet; see VKVM_HAS_PSRAM below.
 *
 * DIFFERENCES THAT ARE NOT PIN NUMBERS
 *
 * The status light is a plain LED on GP25, not a WS2812. That is a different driver, not
 * a different pin -- see led.c. It can only show two states, so the stage colours become
 * blink patterns, and the "still alive" heartbeat matters more rather than less.
 */

#ifndef VKVM_BOARD_PICO_PLUS2_H
#define VKVM_BOARD_PICO_PLUS2_H

#define VKVM_BOARD_NAME     "Pimoroni Pico Plus 2 (UNVERIFIED)"

/*
 * Display on SPI0. On an RP2350B the SPI signals repeat every 8 pins across 48, so these
 * are choices rather than the only option they were on a 15-pin board.
 */
#define VKVM_LCD_SPI        spi0
#define VKVM_PIN_LCD_SCK    2
#define VKVM_PIN_LCD_MOSI   3
#define VKVM_PIN_LCD_DC     4
#define VKVM_PIN_LCD_CS     5
#define VKVM_PIN_LCD_RST    6
#define VKVM_PIN_LCD_BL     7

/* Keys, one pin each. Room here for the two soft keys the application manager needs. */
#define VKVM_PIN_KEY_UP     8
#define VKVM_PIN_KEY_DOWN   9
#define VKVM_PIN_KEY_LEFT   10
#define VKVM_PIN_KEY_RIGHT  11
#define VKVM_PIN_KEY_FIRE   12
#define VKVM_PIN_KEY_SOFT1  13
#define VKVM_PIN_KEY_SOFT2  14

/*
 * SD on SPI1, a separate bus from the display -- which the verified board could not do.
 * No sharing means no per-transaction baud switching and no contention with the panel.
 */
#define VKVM_SD_SPI         spi1
#define VKVM_PIN_SD_SCK     26      /* SPI1 SCK */
#define VKVM_PIN_SD_MOSI    27      /* SPI1 TX  */
#define VKVM_PIN_SD_MISO    28      /* SPI1 RX  */
#define VKVM_PIN_SD_CS      29
#define VKVM_PIN_SD_DETECT  22      /* card detect, if the socket has the contact */

/* A plain LED, not a WS2812. */
#define VKVM_LED_KIND       VKVM_LED_GPIO
#define VKVM_PIN_LED        25

/*
 * Sound: I2S to a MAX98357A, on the run between the keys and the card detect.
 *
 * BCLK AND LRCLK MUST BE ADJACENT, IN THAT ORDER -- they are a side-set pair in the PIO
 * program (src/i2s.pio) and side-set pins are consecutive by construction. That costs
 * nothing on a board with 48 GPIO, and it is the one thing that stopped the RP2350B-MINI-A
 * from having sound at all; see its board file.
 *
 * NOT VERIFIED, like everything else here.
 */
#ifndef VKVM_HAS_AUDIO
#define VKVM_HAS_AUDIO      1
#endif
#define VKVM_PIN_I2S_BCLK   16
#define VKVM_PIN_I2S_LRC    17      /* MUST be BCLK + 1 */
#define VKVM_PIN_I2S_DIN    18

/*
 * Declared capabilities.
 *
 * Both are 0, and both are 0 for the same reason: nothing implements them yet.
 *
 * A board file describes what this build can do on that board, not what the board is
 * capable of. Declaring a capability the tree cannot deliver makes the board fail to
 * compile -- vkvm_pins.h enforces that on purpose -- and a starting point that does not
 * build is no use to whoever picks this up. Set VKVM_HAS_SD to 1 the moment a driver
 * exists; the pins above are already right and unshared with the display.
 *
 * VKVM_HAS_PSRAM stays 0 even though the board has 8MB. The SDK defines this board's
 * PSRAM chip select (GP47) and ships no code to bring it up -- the QMI window must be
 * configured before a single byte is readable. Setting this to 1 without that work would
 * describe memory that does not answer.
 */
/*
 * The same 256KB/288KB as the verified board, and for the same reason: SRAM is 520KB on
 * every RP2350, whatever else differs. Flash and pin count do not buy heap.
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

#define VKVM_HAS_SD         0
#define VKVM_HAS_PSRAM      0

#endif /* VKVM_BOARD_PICO_PLUS2_H */
