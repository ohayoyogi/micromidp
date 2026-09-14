/*
 * Waveshare ESP32-S3-Zero.
 *
 * ESP32-S3FH4R2: 4MB flash and 2MB PSRAM, both in the package.
 *
 * NOT YET VERIFIED ON HARDWARE.
 *
 * WHICH PINS THIS BOARD REALLY GIVES YOU
 *
 * The board brings out its GPIO in two groups, and only one of them is practical to wire:
 * a pair of 9-pin headers at 2.54mm, and a pair of 8-pin pads at 2.00mm. The fine-pitch
 * pads are for reflowing this board onto another one, not for a jumper wire.
 *
 * An earlier version of this file assigned GPIO14, GPIO15 and GPIO16, which are on the
 * pads. Everything below stays inside GPIO1..GPIO13, which is the set that has been
 * confirmed usable, and treats anything above it as absent.
 *
 * That is twelve pins once GPIO3 is set aside. The reason for setting it aside is weaker
 * than "strapping pin" makes it sound, and is written out below rather than asserted.
 *
 * Twelve is exactly what a display with backlight control, a reserved MISO and five game
 * keys need, with nothing left over. No soft keys: nothing running here uses them, and
 * spending the last pins on MIDP's application manager before anything needs it would
 * have cost the backlight, which is used on every boot.
 *
 * If the 2.00mm pads turn out to be wirable, soft keys are the first thing to add.
 *
 * WHY THE DISPLAY'S THREE FAST LINES ARE NOT FREE CHOICES
 *
 * They are SPI2's IO_MUX pins. An ESP32-S3 can route a SPI peripheral to any pin through
 * the GPIO matrix, but only its own IO_MUX pins run at full speed -- through the matrix
 * the clock caps around 40MHz and picks up skew. On a display that is the frame rate.
 *
 * GPIO13 is deliberately empty. It is FSPIQ, the bus's MISO, and the only reason to want
 * MISO here is an SD card. The display never reads back, so reserving it costs nothing
 * now and saves rewiring later.
 *
 * PINS THAT ARE NOT AVAILABLE AT ALL:
 *   GPIO0        BOOT strapping / button
 *   GPIO3        see the note below -- probably usable, deliberately left alone
 *   GPIO19/20    native USB D-/D+ -- this is the console
 *   GPIO21       the on-board WS2812
 *   GPIO26..32   in-package flash and PSRAM
 *   GPIO33..37   not brought out
 *   GPIO43/44    UART0
 *   GPIO45       flash/PSRAM voltage strapping
 */

#ifndef VKVM_BOARD_ESP32S3_ZERO_H
#define VKVM_BOARD_ESP32S3_ZERO_H

#define VKVM_BOARD_NAME     "Waveshare ESP32-S3-Zero"

/* ---- display: SPI2 (FSPI), IO_MUX pins for the fast three ------------------------- */
#define VKVM_LCD_SPI_HOST   SPI2_HOST
#define VKVM_PIN_LCD_SCK    12      /* FSPICLK */
#define VKVM_PIN_LCD_MOSI   11      /* FSPID   */
#define VKVM_PIN_LCD_CS     10      /* FSPICS0 */
#define VKVM_PIN_LCD_DC     9
#define VKVM_PIN_LCD_RST    8
/*
 * The backlight is driven rather than tied to 3V3, which is worth a pin: it keeps the
 * panel dark until the controller has been initialised. A panel lit before that shows the
 * controller's uninitialised RAM, which looks exactly like a fault on first power-on --
 * the worst possible moment for a misleading symptom.
 */
#define VKVM_PIN_LCD_BL     7

/* Reserved, not assigned: GPIO13 is FSPIQ (MISO), kept for an SD card. */
#define VKVM_PIN_SPI_MISO   13

/* ---- keys: one pin each, switch to ground, internal pull-up ----------------------- */
/*
 * One pin per key rather than a matrix. A matrix without diodes reports a fourth key
 * nobody pressed when three are held, and an action game holds three constantly.
 */
#define VKVM_PIN_KEY_UP     1
#define VKVM_PIN_KEY_DOWN   2
#define VKVM_PIN_KEY_LEFT   4
#define VKVM_PIN_KEY_RIGHT  5
#define VKVM_PIN_KEY_FIRE   6

/*
 * No VKVM_PIN_KEY_SOFT1 or SOFT2. keys.c compiles whichever of them exist, so a board
 * that has the pins gets them and this one reports five keys.
 */

/* ---- status light ---------------------------------------------------------------- */
#define VKVM_LED_KIND       VKVM_LED_WS2812
#define VKVM_PIN_LED        21

/* ---- what this build can drive on this board ------------------------------------- */
/* No amplifier wired. Rule 6 in docs/AUDIO.md: a board without one still builds and
 * still runs; vkvm_audio_open() reports that there is nothing. */
#define VKVM_HAS_AUDIO      0

#define VKVM_HAS_SD         0       /* MISO reserved above; no driver yet */
#define VKVM_HAS_PSRAM      1       /* 2MB quad, brought up by ESP-IDF itself */

/* How much of that PSRAM the VM takes. 512KB is past the 384KB the heaviest measured
 * MIDlet wanted, and a quarter of what this board has. The pool is the heap plus 64KB. */
#define VKVM_HEAP_KB        512
#define VKVM_POOL_KB        576

/*
 * GPIO3: unassigned, and probably free.
 *
 * ESP-IDF's GPIO table marks it a strapping pin, which is why nothing here uses it. But
 * the function it straps -- selecting JTAG between the USB bridge and the pads -- is only
 * sampled when the eFuse STRAP_JTAG_SEL is burned, and that eFuse is 0 on a stock part.
 * On an untouched board GPIO3 is therefore an ordinary GPIO, and the "held down at reset"
 * hazard does not exist.
 *
 * It is still the last pin to spend, for a reason that is about evidence rather than
 * hardware: Espressif's own materials disagree about it. The GPIO table says GPIO3 is the
 * strapping pin; the eFuse table's description of STRAP_JTAG_SEL says the strap is gpio10.
 * One of those is wrong and there is no way to tell which from here. Nothing needed a
 * twelfth pin, so the cost of being wrong was zero.
 *
 * If a pin is wanted later, this is the one, and an SD card's chip select is the best use
 * for it -- a chip select is driven rather than sensed, so even a real strapping pin would
 * idle in whatever state the board needs. That plus the MISO reserved above completes an
 * SD card without touching anything else.
 */

#endif /* VKVM_BOARD_ESP32S3_ZERO_H */
