/*
 * Spotpear RP2350B-MINI-A -- RP2350B, 48 GPIO, WS2812, sold with or without 8MB PSRAM.
 *
 * NOT VERIFIED. No board of this kind has been near this code. Everything below was read
 * off the vendor's schematic and pinout, not measured:
 *
 *   https://spotpear.com/index.php/wiki/Raspberry-Pi-Pico-2-RP2350-Linux-MINI-RP2350B-USB.html
 *   https://cdn.static.spotpear.com/uploads/picture/learn/ESP32/RP2350B-MINI-A/RP2350B-MINI-A.pdf
 *
 * WHAT IT FIXES, AND WHAT IT DOES NOT
 *
 * It answers both of the verified board's shortages of pins, and neither of its shortages
 * of memory. That distinction is the whole reason to read this comment.
 *
 *   48 GPIO      SD, both soft keys and I2S audio all fit at once, with UART0 kept free.
 *   WS2812       on GP20, WHICH IS NOT ON A HEADER -- a status light that costs no pin.
 *   BOOT + RUN   two buttons. Recovery is a button press, unlike the ESP32-S3-Nano.
 *
 *   16MB flash   enough that MIDP's own application manager fits, which no RP2350 has run.
 *                Reported by the owner of a board; the vendor's page does not say. Check
 *                with picotool info -a, and see the .cmake if yours differs.
 *
 *   520KB SRAM   UNCHANGED. RP2350B is the same die in a bigger package.
 *
 * The screen default stays at 176x220 and the pool at 288KB, matching the verified board.
 *
 * BUT THAT IS A DEFAULT NOW, NOT A CEILING, AND THE COMMENT THAT USED TO STAND HERE WAS
 * WRONG BY THE TIME THE PSRAM WORKED. It said 240x320 could not fit because the
 * framebuffer and the VM share 520KB. They did -- while the heap was in SRAM. With
 * VKVM_HEAP_IN_PSRAM the arithmetic is 150KB of framebuffer plus 113KB of static state
 * against 520, leaving 257KB, which is room for 240x320 AND a second buffer for an
 * asynchronous transfer. Neither is implemented; both are now possible.
 *
 * The second buffer belongs in SRAM rather than PSRAM: DMA out of PSRAM uses the QMI, which
 * is also fetching instructions from flash.
 *
 * TWO PINS ARE SPOKEN FOR AND DO NOT APPEAR BELOW
 *
 *   GP19   PSRAM chip select. The schematic runs it to the PSRAM's CE# through R101 (0R)
 *          with R100 (10K) pulling up. Left alone even on the variant sold without the
 *          chip, because the pull-up may well be fitted regardless and a board file that
 *          is only correct for one of two SKUs is a trap.
 *   GP20   WS2812 data. Not brought out to either header, which is why the light below
 *          is free rather than a pin traded for it.
 *
 * And one is suspect rather than known:
 *
 *   GP24   appears in the schematic's power section beside a VBUS divider (R10 5K6,
 *          R11 10K). On a Pico that pin is VBUS detect and this board looks like it
 *          copies the arrangement. NOT USED BELOW. If a later map wants it, measure it
 *          first -- an input quietly held at VBUS/2 reads as neither level reliably.
 *
 * HEADERS, AND THE REASON THIS MAP LOOKS SCATTERED
 *
 * Two rows of 25, and every GPIO the chip has is on one of them or on the bottom edge:
 *
 *   P1 (left)    GP0..GP19, GP21..GP25
 *   P2 (right)   5V, GND, 3V3, 3V3_EN, GND, GP47..GP28
 *   bottom       GP26, GP27, GND, RST
 *
 * ONLY THE ODD POSITIONS ARE ON A 2.54mm PITCH. Reported by the owner of a board. So half
 * of each header cannot take a normal header strip, and the half that can is:
 *
 *   P1   GP0 GP2 GP4 GP6 GP8 GP10 GP12 GP14 GP16 GP18   GP21 GP23 GP25
 *   P2   5V  3V3  GND   GP46 GP44 GP42 GP40 GP38 GP36 GP34 GP32 GP30 GP28
 *
 * NOTE WHERE THE PARITY FLIPS. Positions 1..20 carry GP0..GP19, so an odd position is an
 * even GPIO -- but GP20 is the WS2812 and is not brought out, so positions 21..25 carry
 * GP21..GP25 and the relationship inverts. That is why the list above is even numbers
 * followed by odd ones, and it is worth checking on the board rather than trusting: the
 * two possible answers share no pin at all, so guessing wrong is wrong everywhere.
 *
 * MOSI IS NOT A CHOICE. IT IS GP23.
 *
 * SPI0's TX function exists only on GP3, GP7, GP19, GP23, GP35 and GP39, and of those only
 * GP23 is reachable. Everything else here was then arranged around it:
 *
 *   SCK   GP2, GP6, GP18, GP34 or GP38 are the reachable SPI0 clocks. GP18 is the one
 *         nearest GP23 -- two usable positions away -- so the bus stays together at the
 *         bottom of P1 instead of running the length of the board.
 *   the   DC, CS, RST and backlight are plain GPIO and go wherever is convenient, which
 *   rest  is the remaining usable positions beside the two that were forced.
 *
 * A consequence worth knowing before wiring: the display module's own pin order puts SCK
 * and MOSI next to each other, and here they are two positions apart with DC between them.
 * One jumper crosses. There is no arrangement that avoids it.
 *
 * UART0 IS HALF GONE, AND THE HALF THAT MATTERS SURVIVES
 *
 * GP1 is UART0 RX and sits on an even position, so nothing can be wired to it. GP0 is TX
 * and is reachable, and TX is the direction that matters for the job this pin was being
 * saved for: reading a log out of a board whose USB has stopped answering. Kept free.
 *
 * The soft keys are on P2 rather than beside the game keys, because keeping GP0 free left
 * only six usable positions on P1 above the display and seven keys wanted them.
 */

#ifndef VKVM_BOARD_RP2350B_MINI_A_H
#define VKVM_BOARD_RP2350B_MINI_A_H

#define VKVM_BOARD_NAME     "Spotpear RP2350B-MINI-A"

/*
 * Display on SPI0, at the same pins as the verified board and the Pico Plus 2. On an
 * RP2350 the SPI functions repeat every sixteen pins, so GP2/GP3 are a choice rather than
 * the only option -- and keeping the choice identical across three boards means a display
 * that does not come up is a wiring question, not a "which board is this" question.
 */
#define VKVM_LCD_SPI        spi0
#define VKVM_PIN_LCD_BL     14      /* P1 position 15 */
#define VKVM_PIN_LCD_RST    16      /* P1 position 17 */
#define VKVM_PIN_LCD_SCK    18      /* P1 position 19 -- SPI0 SCK */
#define VKVM_PIN_LCD_DC     21      /* P1 position 21 */
#define VKVM_PIN_LCD_MOSI   23      /* P1 position 23 -- SPI0 TX, the only reachable one */
#define VKVM_PIN_LCD_CS     30      /* P2 position 23 -- MOVED off GP25, see the I2C note */

/*
 * Keys, one pin each -- no matrix. A matrix without diodes reports a fourth key nobody
 * pressed when three are held, and an action game holds three constantly. With 48 GPIO
 * there is nothing to trade.
 *
 * Both soft keys are here, which the verified board could not manage: MIDP's application
 * manager puts its menus on them, so having them wired is what makes trying the AMS a
 * software question rather than a wiring one.
 */
#define VKVM_PIN_KEY_UP     2       /* P1 position 3  */
#define VKVM_PIN_KEY_DOWN   4       /* P1 position 5  */
#define VKVM_PIN_KEY_LEFT   6       /* P1 position 7  */
#define VKVM_PIN_KEY_RIGHT  8       /* P1 position 9  */
#define VKVM_PIN_KEY_FIRE   10      /* P1 position 11 */

/* On P2, immediately below its power pins. See the note about UART0 above for why they are
 * not beside the game keys. */
#define VKVM_PIN_KEY_SOFT1  46      /* P2 position 7  */
#define VKVM_PIN_KEY_SOFT2  44      /* P2 position 9  */

/*
 * SD ON THE DISPLAY'S BUS, because a separate one cannot be wired here.
 *
 * SPI1's TX function exists only on GP11, GP15, GP27, GP31, GP43 and GP47, and NOT ONE of
 * those is on a usable position. So the second bus is unavailable at this pitch, whatever
 * else is given up -- an earlier version of this map put SD on GP26/GP27, which are on the
 * bottom edge and not on either header at all.
 *
 * Sharing SPI0 is how these modules with a card socket behind the panel are wired anyway.
 * The cost, when someone writes the driver, is that the display and the card want
 * different clock rates, so the baud has to be set per transaction.
 *
 * MISO is needed here where the display did not need it: a card is read as well as
 * written. SPI0's RX is on GP0, GP4, GP16, GP20, GP32 and GP36; of the reachable ones GP0
 * is UART, GP4 is a key and GP16 is the display's reset, which leaves P2.
 */
#define VKVM_SD_SPI         spi0    /* shared with the display */
#define VKVM_PIN_SD_SCK     18      /* shared -- P1 position 19 */
#define VKVM_PIN_SD_MOSI    23      /* shared -- P1 position 23 */
#define VKVM_PIN_SD_MISO    36      /* SPI0 RX, P2 position 17 */
#define VKVM_PIN_SD_CS      38      /* P2 position 15 */

/* ---- the twelve-key pad, on an I2C expander -------------------------------------- */
/*
 * ONE ODD PIN HAD TO BE FREED FOR THE CLOCK, AND ONLY THREE WERE REACHABLE.
 *
 * Twelve more keys is twelve pins this board does not have: the 2.54mm constraint leaves
 * seven free in total, which a 4x3 matrix would consume entirely, leaving nothing for the
 * I2S audio docs/AUDIO.md is waiting to place. An expander costs two.
 *
 * Except that an RP2350's I2C clock must be an odd GPIO -- SCL exists only on the n%4 == 1
 * and 3 pins -- and every free reachable pin here is even. The odd ones that are reachable
 * are GP21, GP23 and GP25, and the display had all three:
 *
 *   GP23  MOSI. IMMOVABLE -- the only reachable SPI0 TX on this board.
 *   GP21  DC. Movable in principle, and sits between SCK and MOSI.
 *   GP25  CS. Movable, driven by gpio_put rather than the SPI block, and at the end of
 *         the header away from the two fast lines.
 *
 * CS moved, to GP30 on the other header. GP25 is the better one to give up: it puts the
 * clock at the edge of the connector rather than between SCK and MOSI, and chip select is
 * asserted once per transfer where DC toggles within one.
 *
 * An earlier version moved DC to GP12 instead. GP12 turned out to be unavailable on the
 * board in hand, which is the sort of thing a pin map learns from the person holding it.
 *
 * One display wire moved either way, and hardware I2C became possible. The alternatives
 * were bit-banging or spending a PIO state machine, with the WS2812 already holding one.
 */
#define VKVM_HAS_KEYPAD     1
#define VKVM_I2C_INST       i2c0
#define VKVM_PIN_I2C_SCL    25      /* P1 position 25 -- I2C0 SCL */
#define VKVM_PIN_I2C_SDA    28      /* P2 position 25 -- I2C0 SDA */
/* MCP23017 with all three address pins to ground. */
#define VKVM_KEYPAD_ADDR    0x20

/* ---- sound: NOT ON THIS BOARD, AND THE REASON IS THE PITCH AGAIN ------------------ */
/*
 * The note at the bottom of this file says I2S needs three pins and that GP34 / GP32 /
 * GP30 are them. The count was right and the conclusion was not, and it was written before
 * there was a driver to check it against.
 *
 * BCLK AND LRCLK HAVE TO BE ADJACENT GPIO, IN THAT ORDER. The RP2350 has no I2S peripheral,
 * so the clocks come out of a PIO side-set pair (targets/rp2350/src/i2s.pio), and side-set
 * pins are consecutive by construction -- the hardware has no field for a second, unrelated
 * pin.
 *
 * On this board no two adjacent GPIO are both reachable. Only the odd positions are on a
 * 2.54mm pitch; P1 positions 1..20 carry the EVEN GPIO; and the three odd ones that appear
 * after the parity flip at position 21 -- GP21, GP23, GP25 -- are the display's DC, the only
 * reachable SPI0 TX, and the I2C clock. Every free reachable pin is therefore even, and an
 * even pin's neighbour is not reachable.
 *
 * WHAT WOULD MAKE IT POSSIBLE, cheapest first:
 *
 *   solder to an even position    The pads are there; they are simply not on the grid a
 *                                 header strip uses. One wire is the whole fix.
 *   drive LRCLK from the SET      SET, OUT and side-set each have their own pin base, so
 *   group rather than side-set    LRCLK could be any pin. It costs an instruction inside a
 *                                 cycle budget that is currently exact, and moves the word
 *                                 select by half a bit clock. Not attempted: it is a real
 *                                 change to a program whose timing nothing here can test.
 *
 * Until then this is 0, which is a supported state and not a failure -- MIDlets play
 * everything silently (rule 6 in docs/AUDIO.md) and the board says so once at startup.
 */
#ifndef VKVM_HAS_AUDIO
#define VKVM_HAS_AUDIO      0
#endif

/* ---- status light ---------------------------------------------------------------- */
/*
 * A WS2812 on GP20, and GP20 is on neither header. So this board gets the full colour
 * status display -- which on a machine with no screen yet is the entire user interface --
 * without spending anything. Both ESP32-S3 boards here have their light either unconnected
 * from the factory or on the strapping pins; this one just works.
 *
 * GRB, the standard order -- confirmed on hardware 2026-08-31, and not by looking at it.
 *
 * The driver's default is RGB, because the verified Waveshare board turned out to take red
 * first. This one does not, and the symptom said so precisely: a BLINKING RED during a
 * healthy run. Green and red are the two the stage table swaps if the order is wrong, and
 * the design makes that unambiguous on purpose -- the failure colour is the only one that
 * never moves, so red that breathes cannot be a failure and can only be green arriving in
 * the wrong byte.
 *
 * Blue looks correct either way, which is why the boot colour said nothing: its red and
 * green components are both zero.
 *
 * An earlier version of this comment named the macro VKVM_LED_RGB. The one that selects
 * the standard order is VKVM_LED_GRB; RGB is what you get by defining nothing.
 */
#define VKVM_LED_KIND       VKVM_LED_WS2812
#define VKVM_LED_GRB        1
#define VKVM_PIN_LED        20

/* ---- what this build can do on this board ---------------------------------------- */
/*
 * The same 256KB/288KB as the verified board, and for the same reason: SRAM is 520KB on
 * every RP2350, whatever else differs. Flash and pin count do not buy heap.
 */
/* Defaults. The build may override them -- with the heap in PSRAM there is room for far
 * more than the SRAM figure, and the two are compared by changing one thing at a time. */
#ifndef VKVM_HEAP_KB
#define VKVM_HEAP_KB        256
#endif
#ifndef VKVM_POOL_KB
#define VKVM_POOL_KB        288
#endif

#define VKVM_HAS_SD         0       /* pins above are reserved; no driver yet */

/*
 * THE PSRAM: IT IS 1, AND WHAT IT COST
 *
 * VERIFIED 2026-08-31: 8MB at 75MHz (sys/2), Java heap 1MB, and MIDlets that did not fit
 * in 256KB now run. The bring-up is targets/rp2350/src/psram.c -- the SDK ships none, so
 * it is the QMI's second chip select, the reset sequence and the timing, written here.
 *
 * WHAT THE ANSWER TURNED OUT TO BE was XIP_CTRL_WRITABLE_M1, which resets to 0 and
 * quietly downgrades every write to a read. Three wrong theories came first (timing, QPI
 * entry, the protocol) and each was plausible because the symptom of all four is the
 * same: reads come back as something other than what was written.
 *
 * The paragraphs below are what stood in the way BEFORE any of that, kept because two of
 * the three still apply to anyone raising the heap further.
 *
 * IT IS FOR THE HEAP. Not the screen. The framebuffer stays in SRAM at 176x220 and no
 * argument about it belongs here -- an earlier version of this comment spent most of its
 * length on that and sent the discussion sideways.
 *
 * THE DEMAND IS MEASURED. docs/MEMORY.md's heap floors: twelve MIDlets run in 192KB, but
 * the heaviest measured (Gauge Demo) needs 384KB of heap and a 416KB pool. This board is
 * configured for 256/288. So there are already MIDlets that run on the ESP32-S3 and not
 * here, and 8MB would end that.
 *
 * WHAT IS ACTUALLY IN THE WAY, in order of how much it matters:
 *
 * 1. (EXPIRED at the first successful boot, 2026-08-30.)
 *
 * 2. THE CACHE IS 16KB AND SHARED. XIP_CACHE_SIZE in the SDK's xip_cache.h, serving both
 *    execution from flash and access to PSRAM. It is already worked hard: phoneME's
 *    romized class image is about 1MB of .rodata that the VM reads constantly. Heap
 *    traffic would contend with it.
 *
 *    UNMEASURED, and it is the measurement that decides everything else: put the heap in
 *    PSRAM, run bench.jar, compare the CPU line against the same MIDlet on an SRAM heap.
 *    If it holds up, raise the heap and Gauge Demo runs. If it collapses, PSRAM becomes
 *    the option you select for MIDlets that need the room, not the default.
 *
 * 3. The SDK ships no bring-up: the QMI's second chip select, the PSRAM reset and QPI
 *    entry, the timing. Roughly 200 lines. This is effort, not risk -- it is last on this
 *    list because it is the one thing here that is merely work.
 */
#define VKVM_HAS_PSRAM      1
/* GP19, through R101 (0R) to the part's CE#, with R100 (10K) pulling up. The QMI reaches
 * it as XIP_SS_N_1, which is function 9 on this pin and on no other below GP47. */
#define VKVM_PIN_PSRAM_CS   19

/*
 * Free and REACHABLE after all of the above: GP0 (UART0 TX, kept) and GP34 / GP32 / GP30
 * on P2, plus GP38 if the SD pins are never wired. Three or four pins.
 *
 * I2S audio needs three, and it cannot use these three -- two of them have to be adjacent
 * and none of these are. See the audio section above.
 *
 * The board has 48 GPIO and this map can touch 23 of them. The pitch, not the chip, is
 * what makes pins scarce here -- and it is why twelve keys arrive over two wires rather
 * than twelve.
 */

#endif /* VKVM_BOARD_RP2350B_MINI_A_H */
