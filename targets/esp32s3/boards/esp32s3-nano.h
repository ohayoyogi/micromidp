/*
 * Waveshare ESP32-S3-Nano.
 *
 * ESP32-S3R8 -- 512KB SRAM, 8MB OCTAL PSRAM in package, 16MB flash on a separate part
 * ("Flash 128Mb" in the schematic). Electrically an Arduino Nano ESP32 clone, and that is
 * not a marketing claim: every header pin below matches the Arduino board's GPIO map, and
 * the schematic's own net list confirms it.
 *
 * VERIFIED ON HARDWARE (2026-08-31): boots, mounts, installs, runs MIDP's application
 * manager, launches a MIDlet from it, drives an ILI9341 at 240x320 with the transfer
 * overlapped, and lights the RGB LED. The pin map below came off the schematic before any
 * of that and needed no correction.
 *
 * The one thing still inferred rather than known is the VDD_SPI strap on GPIO45 -- see the
 * LED section. The board has been reset many times since with the LED driven and has come
 * back every time, which is evidence and not proof: it depends on which colour was lit at
 * the moment of each reset.
 *
 * Sources, since /vendor/ is not committed:
 *
 *   https://files.waveshare.com/wiki/ESP32-S3-Nano/ESP32-S3-Nano-Schematic.pdf
 *   https://www.waveshare.com/wiki/ESP32-S3-Nano
 *
 * The URLs rather than a checked-in copy because /vendor/ is not committed. Every pin
 * below was read off the schematic's net names; the wiki's pinout is an image and its
 * resource list contains at least one file belonging to a different board (see the note
 * on the RGB LED at the end).
 *
 * Memory is identical to the YD-ESP32-23, so that board's sdkconfig transfers unchanged
 * and the interesting differences are all in pins and in how it is flashed.
 *
 * THERE IS NO BOOT BUTTON. THIS IS FINE, AND THE REASON IT IS FINE IS A CONSTRAINT
 *
 * The board has a RESET pushbutton and nothing else, and its USB is the ESP32-S3's own --
 * USB_D_P/USB_D_N run to the chip through ESD diodes with no bridge IC anywhere on the
 * schematic. So flashing goes over the built-in USB Serial/JTAG controller, which
 * Espressif documents as able to "put the ESP32-S3 into download mode automatically". No
 * button is needed and esptool needs no special options.
 *
 * What makes that a constraint rather than a convenience is the recovery path. The same
 * documentation lists four ways an application can break it -- reconfiguring GPIO19/20,
 * deep sleep, light sleep, or disabling the controller -- and the recovery is "manually
 * put the ESP32-S3 into download mode by pulling low GPIO0 and resetting the chip".
 *
 * GPIO0 IS NOT ON ANY HEADER OF THIS BOARD. It is the green channel of the RGB LED,
 * reachable only at a 499R pad. So all four failure modes have to be avoided rather than
 * recovered from:
 *
 *   - GPIO19/20 appear nowhere below and are on no header, so they cannot be assigned.
 *   - Nothing here sleeps. javacall_time_sleep spins (B-48) and the VM's idle path uses
 *     vTaskDelay, neither of which stops the USB peripheral.
 *   - The USB Serial/JTAG controller is left alone; the console reaches it as ESP-IDF's
 *     secondary console, which is the default and is why printf works over the one socket.
 *
 * ANY CHANGE THAT TOUCHES SLEEP OR USB ON THIS BOARD SHOULD BE WEIGHED AGAINST NEEDING A
 * SOLDERING IRON TO UNDO IT.
 *
 * PINS: THE DISPLAY IS ON THE ANALOG HEADER AND THE KEYS ARE ON THE DIGITAL ONE
 *
 * Which is upside down as silkscreened, and is the arrangement that works. The three
 * signals whose pin is not a free choice -- SPI2's IO_MUX pins, below -- come out on this
 * board as A4, A5 and A6. Following the labels instead would put the display's fast lines
 * through the GPIO matrix, which caps the clock near 40MHz where IO_MUX runs at 80.
 *
 * On a display that is the frame rate, and the frame rate is what this project measures.
 *
 * JP1, the analog header, in physical order:
 *
 *     3V3  AREF
 *     A0   GPIO1     LCD DC
 *     A1   GPIO2     LCD RST
 *     A2   GPIO3     -- skipped, JTAG select strapping
 *     A3   GPIO4     LCD backlight
 *     A4   GPIO11    LCD MOSI    (FSPID)
 *     A5   GPIO12    LCD SCK     (FSPICLK)
 *     A6   GPIO13    reserved, SD MISO (FSPIQ)
 *     A7   GPIO14    LCD CS
 *     VUSB RESET GND VIN
 *
 * JP2, the digital header:
 *
 *     TX1  GPIO43    free (UART0)
 *     RX   GPIO44    free (UART0)
 *     D2   GPIO5     up
 *     D3   GPIO6     down
 *     D4   GPIO7     left
 *     D5   GPIO8     right
 *     D6   GPIO9     fire
 *     D7   GPIO10    soft1
 *     D8   GPIO17    soft2
 *     D9   GPIO18    free
 *     D10  GPIO21    free
 *     D11  GPIO38    free   (MOSI as labelled)
 *     D12  GPIO47    free   (MISO as labelled)
 *     D13  GPIO48    free   (SCK as labelled; also drives the orange SCK LED)
 *
 * Seven free pins remain on JP2, which is where I2S audio goes when A-01 happens: it needs
 * three, and they have no reason to sit near the display or the keypad.
 *
 * WHY CS IS ON GPIO14 AND NOT ON FSPICS0
 *
 * FSPICS0 is GPIO10, which is D7 over on the other header. Putting CS there would send one
 * display wire across the board for nothing: ESP-IDF's IO_MUX test
 * (esp_driver_spi/src/gpspi/spi_common.c, check_iomux_pins_quad) compares sclk, mosi,
 * miso, quadwp and quadhd against the IO_MUX numbers AND DOES NOT LOOK AT CS. The chip
 * select goes through the GPIO matrix either way, and it is asserted once per transfer
 * rather than once per bit, so the matrix costs nothing measurable.
 *
 * Checked in the ESP-IDF source rather than assumed, because being wrong here halves the
 * frame rate and says nothing about why.
 *
 * PINS THAT ARE NOT AVAILABLE, and why none are used below:
 *   GPIO0            RGB LED green + boot strap. NOT ON A HEADER -- see above
 *   GPIO3            JTAG select strapping. On A2, deliberately left empty
 *   GPIO19/20        native USB D-/D+. Not on a header, and must stay that way
 *   GPIO26..32       flash
 *   GPIO33..37       the octal PSRAM. GPIO35/36/37 are the extra data lines
 *   GPIO45/46        RGB LED blue/red + straps (VDD_SPI, boot). Not on a header
 *
 * The board designer excluded all of these from the headers already, so the map below
 * cannot collide with them by accident. That is worth more than it sounds.
 *
 * THE RGB LED IS NOT A WS2812, WHATEVER THE WIKI LINKS
 *
 * The wiki's resource list includes a WS2812B datasheet, which is wrong for this board --
 * copied from the ESP32-S3-Zero, which does have one. The schematic shows DL1, an
 * SMLP34RGB2W, with three separate 499R resistors (R10/R11/R12) on GPIO46/GPIO0/GPIO45. A
 * WS2812 has one data line and no current-limiting resistors; three resistors and three
 * nets is a plain RGB LED.
 *
 * So led.c's WS2812 path does not apply. VKVM_LED_RGB_GPIO drives it with three LEDC
 * channels instead, and unlike the YD-ESP32-23's light this one needs no solder bridge.
 * The strapping-pin consequences are set out where the code is.
 */

#ifndef VKVM_BOARD_ESP32S3_NANO_H
#define VKVM_BOARD_ESP32S3_NANO_H

#define VKVM_BOARD_NAME     "Waveshare ESP32-S3-Nano (ESP32-S3R8)"

/* ---- display: SPI2 (FSPI), IO_MUX pins for the fast three ------------------------- */
#define VKVM_LCD_SPI_HOST   SPI2_HOST
#define VKVM_PIN_LCD_SCK    12      /* FSPICLK -- A5 */
#define VKVM_PIN_LCD_MOSI   11      /* FSPID   -- A4 */
#define VKVM_PIN_LCD_CS     14      /* A7. Not FSPICS0; see above */
#define VKVM_PIN_LCD_DC     1       /* A0 */
#define VKVM_PIN_LCD_RST    2       /* A1 */
#define VKVM_PIN_LCD_BL     4       /* A3 */

/* FSPIQ, on A6, beside the two lines it belongs with. Reserved for an SD card; the display
 * never reads back. */
#define VKVM_PIN_SPI_MISO   13

/* ---- keys: one pin each, switch to ground, internal pull-up ----------------------- */
/*
 * One pin per key rather than a matrix, for the reason given on the other ESP32-S3 board:
 * a matrix without diodes invents a fourth key when three are held, and an action game
 * holds three constantly.
 *
 * D2..D6 are five consecutive header pins, which matters when the buttons are the part a
 * person physically touches.
 */
#define VKVM_PIN_KEY_UP     5       /* D2 */
#define VKVM_PIN_KEY_DOWN   6       /* D3 */
#define VKVM_PIN_KEY_LEFT   7       /* D4 */
#define VKVM_PIN_KEY_RIGHT  8       /* D5 */
#define VKVM_PIN_KEY_FIRE   9       /* D6 */

/* MIDP's application manager puts its menus on these. Wired so that trying the AMS is a
 * software question rather than a wiring one. */
#define VKVM_PIN_KEY_SOFT1  10      /* D7 */
#define VKVM_PIN_KEY_SOFT2  17      /* D8 */

/* ---- the twelve-key pad, on an I2C expander --------------------------------------- */
/*
 * 0-9, star and hash, on an MCP23017. Same part, same driver and same twelve keys as the
 * RP2350B-MINI-A; only these two lines differ between the machines.
 *
 * WHY D9 AND D10 AND NOT THE LABELLED SDA/SCL
 *
 * The Arduino Nano pinout this board copies puts I2C on A4/A5, which here are GPIO11 and
 * GPIO12 -- FSPID and FSPICLK, the two IO_MUX pins the display needs to reach 80MHz. The
 * silkscreen is right about the Arduino and wrong about what is free on this build.
 *
 * So they come off JP2, and which two is decided by what is left rather than by the
 * peripheral: an ESP32-S3 routes I2C through the GPIO matrix, so ANY pin would work. Of
 * the seven free pins on that header, D11/D12/D13 (GPIO38/47/48) are three consecutive
 * ones, which is exactly what the I2S audio in docs/AUDIO.md needs and where it should
 * go. Taking D9/D10 leaves that block whole.
 *
 * GPIO48 also drives the orange SCK LED, which is another reason not to spend it on a
 * line that toggles continuously.
 *
 * Neither pin is a strapping pin -- those are GPIO0, 3, 45 and 46 on an ESP32-S3, and the
 * board has kept all four off the headers except through the RGB LED.
 */
#define VKVM_HAS_KEYPAD     1
#define VKVM_PIN_I2C_SDA    18      /* D9  */
#define VKVM_PIN_I2C_SCL    21      /* D10 */
/* MCP23017 with all three address pins to ground. */
#define VKVM_KEYPAD_ADDR    0x20

/* ---- I2S audio: MAX98357A ---------------------------------------------------------- */
/*
 * D11/D12/D13, which is the block that was kept whole when the keypad was placed.
 *
 * The keypad went to D9/D10 specifically so these three consecutive pins would stay free
 * for this -- I2S needs exactly three (BCLK, LRC, DIN) and wants them adjacent for the
 * same reason the keys do: a person is going to wire them by hand.
 *
 * GPIO48 also drives the orange SCK LED. That is harmless here -- it will flicker while
 * sound plays, which is a free activity indicator rather than a fault.
 *
 * THE TWO PINS THIS DRIVER DOES NOT CONTROL, and both are why a correctly wired board
 * stays silent:
 *
 *   SD    Selects the channel by voltage, and FLOATING IS SHUTDOWN. Tie it to 3V3 through
 *         a resistor (100k) for the mono sum, which is what one speaker wants.
 *   GAIN  Leave it floating for 9dB. Ground for 12dB, 3V3 for 6dB.
 *
 * See docs/SETUP-ESP32S3-NANO.md.
 */
#define VKVM_HAS_AUDIO      1
#define VKVM_PIN_I2S_BCLK   38      /* D11 -- bit clock */
#define VKVM_PIN_I2S_LRC    47      /* D12 -- word select (LRCLK) */
#define VKVM_PIN_I2S_DIN    48      /* D13 -- data into the amplifier */

/* ---- status light ---------------------------------------------------------------- */
/*
 * An ordinary RGB LED on three pins, NOT a WS2812 -- whatever the wiki's resource list
 * says. It links a WS2812B datasheet, which belongs to the ESP32-S3-Zero; the schematic
 * for this board shows DL1, an SMLP34RGB2W, with three separate 499R resistors
 * (R10/R11/R12) on GPIO46, GPIO0 and GPIO45. A WS2812 has one data line and no
 * current-limiting resistors, so three resistors and three nets settles it.
 *
 * Active low: the common pin goes to 3V3 and each colour sinks through its resistor.
 *
 * ALL THREE ARE STRAPPING PINS. That is where the board put the LED, not a choice made
 * here, and the consequences are written out at length in main/led.c. The short version:
 * green lit across a reset asks for download mode, and blue dark across a reset would ask
 * for 1.8V flash if that strap were still live -- which it presumably is not, since
 * Arduino's own Nano ESP32 drives the same pin for the same purpose.
 *
 * IF THIS BOARD EVER FAILS TO COME BACK FROM A RESET, TURN THIS OFF FIRST:
 * VKVM_LED_KIND to VKVM_LED_NONE, one line, and the board is unchanged otherwise.
 */
#define VKVM_LED_KIND       VKVM_LED_RGB_GPIO
#define VKVM_LED_ACTIVE_LOW 1
#define VKVM_PIN_LED_R      46
#define VKVM_PIN_LED_G      0
#define VKVM_PIN_LED_B      45

/* ---- what this build can drive on this board ------------------------------------- */
#define VKVM_HAS_SD         0       /* MISO reserved above; no driver yet */
#define VKVM_HAS_PSRAM      1       /* 8MB octal, brought up by ESP-IDF itself */

/*
 * The same figures as the YD-ESP32-23: the two boards have the same 8MB, and 1MB is
 * already well past the heaviest MIDlet measured (384KB). phoneME commits its whole heap
 * at startup, so an unused megabyte is a resident megabyte and there is nothing to gain by
 * raising it.
 */
#define VKVM_HEAP_KB        1024
#define VKVM_POOL_KB        1088

#endif /* VKVM_BOARD_ESP32S3_NANO_H */
