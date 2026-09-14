/*
 * VCC-GND Studio YD-ESP32-23 (also sold as YD-ESP32-S3).
 *
 * ESP32-S3-WROOM-1 N16R8: 16MB flash, 8MB octal PSRAM. An ESP32-S3-DevKitC-1 clone with
 * two USB sockets: a CH343P USB-to-UART bridge, and the ESP32-S3's own native USB.
 *
 * VERIFIED ON HARDWARE (2026-08-27): installs a suite, runs a MIDlet on an ILI9341 at
 * 176x220 and 21.5fps, with 8MB of octal PSRAM brought up and 1.2MB of it in use.
 *
 * WHY THIS BOARD IS EASY WHERE THE S3-ZERO WAS NOT
 *
 * Pins. The Zero brings out fifteen wirable GPIO and the map there had to give up soft
 * keys to keep backlight control. Here everything fits, both soft keys included.
 *
 * EVERYTHING IS ON ONE HEADER, AND THAT IS THE POINT OF THIS PARTICULAR MAP
 *
 * All fourteen signals sit on J1, which also carries 3V3, 5V and GND at its two ends, so
 * the display and the keypad are wired to a single row and nothing crosses the board.
 * An earlier version put RST on GPIO21 and the backlight on GPIO47, both on J3, which
 * worked and meant running two of the six display wires around to the far side.
 *
 * J1 in physical order, top to bottom:
 *
 *     3V3  3V3  RST(chip)
 *     4    5    6    7        up / down / left / right
 *     15   16   17            fire / soft1 / soft2
 *     18   8                  LCD backlight / LCD reset
 *     3    46                 strapping -- deliberately skipped
 *     9                       spare; FSPIHD, the natural SD chip select
 *     10   11   12            LCD CS / MOSI / SCK   (SPI2 IO_MUX)
 *     13                      spare; FSPIQ, the bus MISO, kept for SD
 *     14                      LCD DC
 *     5V   GND
 *
 * The keys land in one unbroken run of seven and the display in another, with the two
 * strapping pins forming the gap between them. That is a coincidence of this board's
 * header order, not a design, but it is worth not disturbing.
 *
 * WHY THE DISPLAY'S THREE FAST LINES ARE NOT FREE CHOICES
 *
 * They are SPI2's IO_MUX pins. An ESP32-S3 can route a SPI peripheral to any pin through
 * the GPIO matrix, but only its own IO_MUX pins run at full speed -- through the matrix
 * the clock caps around 40MHz and picks up skew. On a display that is the frame rate.
 *
 * GPIO13 is left empty. It is FSPIQ, the bus's MISO, and the only reason to want MISO
 * here is an SD card; GPIO9 (FSPIHD) is left free beside it for the chip select. The
 * display never reads back, so reserving both costs nothing now.
 *
 * PINS THAT ARE NOT AVAILABLE, and why none are used below:
 *   GPIO0            BOOT button / strapping
 *   GPIO3            JTAG select strapping
 *   GPIO19/20        native USB D-/D+
 *   GPIO26..34       in-package flash
 *   GPIO35/36/37     the octal PSRAM's extra data lines. Real, not boilerplate.
 *   GPIO43/44        UART0, which is the CH343P bridge
 *   GPIO45/46        strapping (VDD_SPI voltage, boot mode)
 *
 * THE PSRAM IS OCTAL, AND THE FIRST GUESS HERE WAS WRONG
 *
 * A listing describing this board as "8MB flash, 2MB PSRAM" led to configuring quad, on
 * the reasoning that 2MB means an -R2 part and R2 parts are quad. The board is an N16R8:
 * 16MB and 8MB, and R8 is octal.
 *
 * Worth keeping because the evidence that was dismissed turned out to be the good one.
 * The board's own documentation says "8-line SPI flash/PSRAM communication" and reserves
 * GPIO35..37 -- which is exactly and only what an octal part needs. That was read as
 * WROOM-1 family boilerplate. It was a description of this board.
 */

#ifndef VKVM_BOARD_YD_ESP32_23_H
#define VKVM_BOARD_YD_ESP32_23_H

#define VKVM_BOARD_NAME     "VCC-GND YD-ESP32-23 (ESP32-S3 N16R8)"

/* ---- display: SPI2 (FSPI), IO_MUX pins for the fast three ------------------------- */
#define VKVM_LCD_SPI_HOST   SPI2_HOST
#define VKVM_PIN_LCD_SCK    12      /* FSPICLK */
#define VKVM_PIN_LCD_MOSI   11      /* FSPID   */
#define VKVM_PIN_LCD_CS     10      /* FSPICS0 */
#define VKVM_PIN_LCD_DC     14
#define VKVM_PIN_LCD_RST    8
#define VKVM_PIN_LCD_BL     18

/* Reserved for an SD card, not assigned: GPIO13 is FSPIQ (MISO), GPIO9 is FSPIHD and
 * would serve as the chip select. Both sit on the display's bus, which is how these
 * modules with a card socket behind the panel are wired anyway. */
#define VKVM_PIN_SPI_MISO   13

/* ---- keys: one pin each, switch to ground, internal pull-up ----------------------- */
/*
 * One pin per key rather than a matrix. A matrix without diodes reports a fourth key
 * nobody pressed when three are held, and an action game holds three constantly. There
 * are pins to spare here, so there is nothing to trade.
 */
#define VKVM_PIN_KEY_UP     4
#define VKVM_PIN_KEY_DOWN   5
#define VKVM_PIN_KEY_LEFT   6
#define VKVM_PIN_KEY_RIGHT  7
#define VKVM_PIN_KEY_FIRE   15

/* Both soft keys, which the S3-Zero had no pins for. MIDP's application manager puts its
 * menus here; nothing else uses them yet, and having them wired is what makes trying it
 * a software question rather than a wiring one. */
#define VKVM_PIN_KEY_SOFT1  16
#define VKVM_PIN_KEY_SOFT2  17

/* ---- status light ---------------------------------------------------------------- */
/*
 * On-board WS2812 on GPIO48 -- BUT IT IS NOT CONNECTED UNTIL YOU SOLDER A JUMPER.
 *
 * On these boards the LED's data line reaches GPIO48 through an unpopulated 0603 pad,
 * marked by a small gap on the silkscreen under the letters "RGB". Out of the box the gap
 * is open and the LED is wired to nothing. No amount of correct software lights it, and
 * an oscilloscope on GPIO48 shows a clean signal going nowhere.
 *
 * Bridge the two pads with solder (a 10k resistor also works; the value does not matter,
 * it is a link). The vendor's own issue tracker has this -- three users hit it, and the
 * vendor's reply is that clone boards need the bridge -- and it appears in no datasheet
 * or pinout diagram.
 *
 * https://github.com/vcc-gnd/YD-ESP32-S3/issues/1
 *
 * The upside of the arrangement, once you know: GPIO48 is free for anything else on a
 * board that has not been bridged.
 *
 * An earlier version of this file drove GPIO38 as well, on a report that some revisions
 * put the LED there. That was a guess at the wrong layer -- the pin was right all along
 * and the connection was missing -- so it is gone rather than left in as insurance.
 */
#define VKVM_LED_KIND       VKVM_LED_NONE

/*
 * Off, and GPIO48 stays free.
 *
 * Turning it on is one line -- VKVM_LED_WS2812 and VKVM_PIN_LED 48 -- but it is only
 * worth spending the pin once the board has been bridged, and there is no reason to
 * commit a pin to a light before the rest of the pin budget is known.
 */
#if VKVM_LED_KIND != VKVM_LED_NONE
#define VKVM_PIN_LED        48
#endif

/* ---- what this build can drive on this board ------------------------------------- */
/* No amplifier wired. Rule 6 in docs/AUDIO.md: a board without one still builds and
 * still runs; vkvm_audio_open() reports that there is nothing. */
#define VKVM_HAS_AUDIO      0

#define VKVM_HAS_SD         0       /* pins reserved above; no driver yet */
#define VKVM_HAS_PSRAM      1       /* 8MB octal, brought up by ESP-IDF itself */

/*
 * How much of that PSRAM the VM takes.
 *
 * Per board, because the two ESP32-S3 boards here differ by four times in PSRAM and a
 * figure that is comfortable on one is most of the other. The pool is the heap plus 64KB;
 * measured across sixteen MIDlets, MIDP needs the heap plus about 32KB, so this is
 * already slack.
 *
 * 1MB is well past the heaviest MIDlet measured (384KB) and still an eighth of what this
 * board has. Nothing is gained by going higher: phoneME commits the whole heap at
 * startup, so an unused megabyte is a resident megabyte.
 */
#define VKVM_HEAP_KB        1024
#define VKVM_POOL_KB        1088

/*
 * Spare on J1: GPIO9 only -- and it is the one worth having, being FSPIHD and so the
 * natural chip select to pair with the MISO reserved above.
 *
 * The whole of J3 is untouched: GPIO1, GPIO2, GPIO38..GPIO42, plus GPIO21 and GPIO47
 * which this map gave back. Anything added later that does not have to sit beside the
 * display or the keypad belongs over there.
 */

#endif /* VKVM_BOARD_YD_ESP32_23_H */
