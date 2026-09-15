/*
 * Raspberry Pi Pico 2.
 *
 * THE BOARD YOU CAN ALREADY BUY. Every other RP2350 board here came from a specific
 * vendor with a specific header pitch and a specific set of surprises; this one is the
 * reference design, is stocked everywhere, and costs less than the display plugged into
 * it. Someone who wants to see MIDP run on a microcontroller should not first have to
 * source a Spotpear MINI-A.
 *
 * RP2350A, 4MB flash, 520KB SRAM, NO PSRAM. That last one sets everything below.
 *
 * WHAT FITS, AND WHY IT IS 176x220 AND ONE MIDLET
 *
 * The SRAM is the whole budget and none of it is a guess:
 *
 *     VM pool             288 KB   HeapCapacity256K plus the measured 32KB of overhead
 *     static + stack      113 KB   measured with arm-none-eabi-size
 *     frame buffer         77 KB   176x220x2
 *                         -------
 *                         478 KB   of 520
 *
 * 240x320 would want 150KB and does not fit without cutting the heap below what real
 * MIDlets were measured to need (docs/MEMORY.md: twelve run in 192KB of heap, the
 * heaviest measured wants 384KB). The RP2350B-MINI-A escapes this by putting the heap in
 * PSRAM, which this board does not have. That is the only difference that matters between
 * them -- see docs/PHONEME-CHANGES.md, which sets the two out side by side.
 *
 * ONE MIDLET rather than the application manager is a FLASH question, and on this board it
 * is a soft one. The manager needs about 1.5MB of program plus its icons in the suite
 * store; the verified 2MB board could not hold that and this one has 4MB, so it should
 * fit. UNTESTED -- the boot mode default here stays midlet because that is what has been
 * run, and VKVM_BOOT_MODE=ams is one flag away for anyone with the board in hand.
 *
 * PINS: EVERY SIGNAL ON ONE SIDE, IN ORDER
 *
 * Deliberately, because the person following this has jumper wires and no schematic. The
 * display takes GP2..GP7 (physical pins 4-10) and the seven keys take GP8..GP14 (physical
 * 11-19). Both runs are contiguous on the left-hand header, and the two GND pins in the
 * middle of the key run -- physical 13 and 18 -- are where the switches' other side goes.
 *
 * The display pins are the same six the Waveshare RP2350-USB-A uses, so a display that
 * does not come up is a wiring question rather than a which-board-is-this question.
 *
 * GP23, GP24 and GP25 are not on the header: power-save control, VBUS sense, and the
 * onboard LED. GP25 is used below and needs no wire.
 */

#ifndef VKVM_BOARD_PICO2_H
#define VKVM_BOARD_PICO2_H

#define VKVM_BOARD_NAME     "Raspberry Pi Pico 2"

/* ---- display: SPI0 --------------------------------------------------------------- */
/*
 * SPI0's SCK exists only on GP2, GP6 and GP18 on an RP2350A, and its TX only on GP3, GP7
 * and GP19 -- the functions repeat every sixteen pins. GP2/GP3 is the pair that leaves the
 * rest of that header run free, and it is what the other boards here use.
 */
#define VKVM_LCD_SPI        spi0
#define VKVM_PIN_LCD_SCK    2       /* pin 4  -- SPI0 SCK */
#define VKVM_PIN_LCD_MOSI   3       /* pin 5  -- SPI0 TX  */
#define VKVM_PIN_LCD_DC     4       /* pin 6  */
#define VKVM_PIN_LCD_CS     5       /* pin 7  */
#define VKVM_PIN_LCD_RST    6       /* pin 9  */
#define VKVM_PIN_LCD_BL     7       /* pin 10 -- PWM, so the backlight can be dimmed */

/* ---- keys: one pin each, switch to ground, internal pull-up ----------------------- */
/*
 * No matrix. Without diodes a matrix reports a fourth key nobody pressed when three are
 * held, and an action game holds three constantly. With 26 free GPIO there is nothing to
 * trade for.
 *
 * BOTH SOFT KEYS ARE HERE, which the 2MB Waveshare board could not manage. MIDP's
 * application manager puts its menus on them, so having them wired is what makes trying
 * VKVM_BOOT_MODE=ams a software question rather than a soldering one.
 */
#define VKVM_PIN_KEY_UP     8       /* pin 11 */
#define VKVM_PIN_KEY_DOWN   9       /* pin 12 */
#define VKVM_PIN_KEY_LEFT   10      /* pin 14 */
#define VKVM_PIN_KEY_RIGHT  11      /* pin 15 */
#define VKVM_PIN_KEY_FIRE   12      /* pin 16 */
#define VKVM_PIN_KEY_SOFT1  13      /* pin 17 */
#define VKVM_PIN_KEY_SOFT2  14      /* pin 19 */

/* ---- the twelve-key pad, on an I2C expander (optional) ---------------------------- */
/*
 * I2C1, on the two pins immediately after the keys. An RP2350's I2C clock can only be an
 * odd GPIO -- SCL exists on the n%4 == 1 and 3 pins and nowhere else -- which cost the
 * MINI-A a display wire to satisfy. Here GP19 is odd and free, so it costs nothing.
 *
 * Wiring is optional: without an expander the board keeps its seven keys and says so once
 * at startup. See docs/SETUP.md for the part and its wiring.
 */
#define VKVM_HAS_KEYPAD     1
#define VKVM_I2C_INST       i2c1
#define VKVM_PIN_I2C_SDA    18      /* pin 24 -- I2C1 SDA (n%4 == 2) */
#define VKVM_PIN_I2C_SCL    19      /* pin 25 -- I2C1 SCL (n%4 == 3) */
/* MCP23017 with all three address pins to ground. */
#define VKVM_KEYPAD_ADDR    0x20

/* ---- status light ---------------------------------------------------------------- */
/*
 * The onboard LED on GP25. Not on any header and needs no wire, which on a board with no
 * screen attached yet is the entire user interface: it says whether the thing is alive,
 * and the breathing says whether it is still running rather than stopped.
 *
 * One colour rather than the WS2812 the other boards have, so the stages come out as
 * patterns instead: see led.c.
 */
#define VKVM_LED_KIND       VKVM_LED_GPIO
#define VKVM_PIN_LED        25

/* ---- sound: I2S to a MAX98357A ---------------------------------------------------- */
/*
 * Three wires, and the choice of pins is almost free: the RP2350 has no I2S peripheral, so
 * this is driven by PIO (src/i2s.pio), and PIO can put a signal on any GPIO.
 *
 * ALMOST. BCLK AND LRCLK MUST BE ADJACENT, IN THAT ORDER. They are a side-set pair in the
 * PIO program and side-set pins are consecutive by construction, so GP20 and GP21 go
 * together; src/audio.c refuses to compile a board that says otherwise rather than leaving
 * it to turn up as silence. DIN is unconstrained and sits beside them because the amplifier
 * module's own header has all three in a row.
 *
 * These three are the next free pins after the keypad's I2C, so nothing that already worked
 * moves. GP20-GP22 are physical pins 26, 27 and 29, with a ground at 28 in the middle of
 * them for the amplifier's own.
 *
 * ON THE AMPLIFIER, two pins decide whether it makes any sound and neither is connected to
 * this chip: GAIN to GND (12dB -- the 9dB it floats at is barely audible on a small
 * speaker), and SD left alone on a breakout board, since they pull it up and that selects
 * the left channel. A bare chip is different; see docs/AUDIO.md.
 *
 * WIRING IT IS OPTIONAL. A board with no amplifier says so at startup and MIDlets play
 * everything silently -- rule 6 in docs/AUDIO.md -- so declaring it here costs nothing to
 * anyone who leaves it out.
 */
/*
 * OFF BY DEFAULT ON THIS BOARD, AND THE REASON IS NOT THE PINS.
 *
 * Sound works here -- measured, on hardware. What it costs is the Java heap: JSR-135 takes
 * 25KB of static RAM and the synthesiser another 15KB, and on a board with no PSRAM that
 * comes out of the pool, which drops from 288KB to 240KB. 240KB is below the floor
 * docs/MEMORY.md measured for StarRaid, which this project SHIPS, so a board configured for
 * sound cannot run some of its own sample content.
 *
 * AND IT BUYS NOTHING BACK IN FRAME RATE. At 176x220 the panel's staging buffer cannot hold
 * a whole frame in EITHER configuration -- panel.c said so before audio existed -- so the
 * transfer blocks either way and the picture is identical. The trade is therefore "sound"
 * against "all of the shipped content runs", with nothing else moving.
 *
 * For the board whose job is to be the one you can already buy, the fewest-parts
 * configuration is the right default: three fewer wires, and neither of the amplifier's two
 * silent-failure pins to get wrong.
 *
 * TURNING IT ON IS ONE FLAG, and it needs a phoneME built to match:
 *
 *     VKVM_JSR135=1 scripts/build-phoneme-rp2350.sh
 *     VKVM_BOARD=pico2 VKVM_AUDIO=ON scripts/build-rp2350.sh
 *
 * The build refuses the mismatch rather than producing it -- a no-audio firmware against a
 * JSR-135 library does not merely waste the space, it is 11KB short of fitting at all.
 *
 * The flagship for sound is esp32s3-nano, which has PSRAM and does not have to choose.
 */
#ifndef VKVM_HAS_AUDIO
#define VKVM_HAS_AUDIO      0
#endif
#define VKVM_PIN_I2S_BCLK   20      /* pin 26 -- bit clock */
#define VKVM_PIN_I2S_LRC    21      /* pin 27 -- word select. MUST be BCLK + 1 */
#define VKVM_PIN_I2S_DIN    22      /* pin 29 -- data into the amplifier */

/* ---- what this build can drive on this board ------------------------------------- */
#define VKVM_HAS_SD         0       /* no driver yet */
#define VKVM_HAS_PSRAM      0       /* the board has none */

/*
 * The heap, and the reason it is not larger -- which now depends on whether there is sound.
 *
 * 256KB of Java heap in a 288KB pool, from SRAM, because there is nowhere else. That is the
 * figure the verified 2MB board runs and it is enough for twelve of the sixteen MIDlets
 * measured in docs/MEMORY.md. The four it is not enough for need a board with PSRAM; no
 * amount of configuration here reaches them.
 *
 * WITH AUDIO IT HAS TO COME DOWN, AND THE ARITHMETIC IS NOT CLOSE.
 *
 * Sound costs this board 44KB of static RAM before a single note: JSR-135 adds 25KB of bss
 * (measured -- see docs/AUDIO.md), the synthesiser's arena is 11KB, the DMA blocks 4KB and
 * core 1's stack another 4KB. This board had about 40KB spare.
 *
 * The pool and the frame buffer both come from the C heap, and the C heap has to end before
 * core 0's stack begins. Measured on hardware with a 288KB pool:
 *
 *     usable C heap (bss end -> stack bottom)    375,332
 *     pool 294,912 + frame buffer 77,440 + 10K    382,580
 *                                                --------
 *                                                  -7,248
 *
 * It was over before the VM asked for anything, and the frame buffer's top 7KB sat inside
 * core 0's stack. The failure arrived as the SDK's malloc panic -- "*** PANIC *** Out of
 * memory", no file, no size, no clue which of the two heaps was meant.
 *
 * 240KB of pool leaves about 41KB, which is the working margin the VM's own allocations
 * need. The frame buffer is NOT what was cut: shrinking the screen cannot pay for this on
 * its own (it would have to go to 128x118), and the screen is what anyone looking at the
 * board actually sees.
 *
 * A board built without audio keeps the old figures, because without those 44KB they fit.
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
#if VKVM_HAS_AUDIO
#define VKVM_HEAP_KB        208
#else
#define VKVM_HEAP_KB        256
#endif
#endif
#ifndef VKVM_POOL_KB
#if VKVM_HAS_AUDIO
#define VKVM_POOL_KB        240
#else
#define VKVM_POOL_KB        288
#endif
#endif

#endif /* VKVM_BOARD_PICO2_H */
