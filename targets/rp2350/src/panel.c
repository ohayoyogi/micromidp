/*
 * An ST7789 or ILI9341 panel on SPI0, fed by DMA.
 *
 * ONE DRIVER FOR BOTH, BECAUSE THEY ARE ALMOST THE SAME
 *
 * Everything this driver does at run time -- set a rectangle, stream pixels into it -- is
 * the same command on both controllers, because both speak the MIPI DCS set: CASET, RASET,
 * RAMWR, COLMOD, MADCTL. What differs is the sequence that wakes the panel up and two
 * defaults, so that is all that is conditional below. Writing two drivers would have
 * duplicated the part that matters and hidden how little separates them.
 *
 * WHAT THIS HAS TO GET RIGHT, AND WHY
 *
 * The pixels arrive from MIDP already in the panel's format. gxj_pixel_type is a 16-bit
 * RGB565 value, which is what ST7789 takes, so nothing is converted anywhere -- the frame
 * MIDP drew is the frame that goes out on the wire. That is not luck: RGB565 was what the
 * handsets of 2003 had, and it is what these panels have.
 *
 * The transfer is DMA'd because the processor is the scarce thing here. This chip runs the
 * VM as an interpreter with no JIT, so every cycle spent copying pixels is a cycle not
 * spent running Java. Handing the frame to DMA costs a few instructions to start and
 * nothing after that.
 *
 * BYTE ORDER, WITHOUT A SWAP
 *
 * The panel wants each pixel most significant byte first; the frame buffer holds them as
 * little-endian 16-bit words. Rather than swap 32,768 bytes on the way past, the SPI is put
 * into 16-BIT frame mode for pixel data, where the peripheral shifts each halfword out MSB
 * first by itself. Commands still go out 8 bits at a time, so the mode is changed around
 * them.
 *
 * THINGS THAT WILL LOOK LIKE A BROKEN DRIVER
 *
 *   Colours inverted     ST7789 IPS panels are wired so that INVON is the normal state.
 *                        Without it every colour is its complement, which reads as a
 *                        pixel-format mistake and is not one.
 *   Everything shifted   A 240x240 or 170x320 panel is a window onto a 240x320 controller,
 *                        and the offset is part of the module, not the chip. Set
 *                        PANEL_COL_OFFSET / PANEL_ROW_OFFSET for the panel in hand.
 *                        AN ST7735S IS ALWAYS IN THIS SITUATION -- see below.
 *   Nothing at all       The backlight is a separate pin and is off until driven.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hardware/dma.h"
#include "hardware/gpio.h"
#include "hardware/pwm.h"
#include "hardware/spi.h"
#include "pico/stdlib.h"

#include "vkvm_pins.h"
#include "vkvm_lcd.h"
#include "vkvm_watchdog.h"

/*
 * Which controller.
 *
 *   ILI9341   always 240x320
 *   ST7789    240x320, and 240x240 / 170x320 as windows onto the same controller
 *   ST7735S   132x162 of RAM behind a 128x160, 128x128 or 80x160 panel
 *   ILI9225   176x220, and NOT a MIPI DCS part at all -- see the note above set_window
 *
 * ST7735S IS THE ONE WHERE THE OFFSET IS NOT OPTIONAL. The other two are normally driven
 * at their controller's full size, so offset 0 is right; an ST7735S never is, because no
 * panel is 132x162. Every module puts its glass somewhere inside that, the position is a
 * property of the module rather than of the chip, and the vendors do not agree -- the
 * Adafruit library carries several sets under names like "green tab" and "red tab" for
 * exactly this reason.
 *
 * So the defaults below are the COMMON case for a 128x160 and are a starting point rather
 * than an answer. A wrong one shows as a band of noise down one edge or along the top,
 * with the picture otherwise correct.
 */
#if !defined(VKVM_PANEL_ILI9341) && !defined(VKVM_PANEL_ST7789) && \
    !defined(VKVM_PANEL_ST7735S) && !defined(VKVM_PANEL_ILI9225)
#define VKVM_PANEL_ST7789 1
#endif

/*
 * How many frames to describe on the way out. See docs/SETUP.md; this exists on both
 * drivers deliberately, because the fault it finds belongs to the panel rather than to
 * either board.
 */
#ifndef VKVM_PANEL_TRACE_FRAMES
#define VKVM_PANEL_TRACE_FRAMES 0
#endif

/* OUTSIDE the controller branches on purpose: it has nothing to do with which chip this
 * is, and putting it inside one meant every build that was not ST7735S failed to compile
 * on a name it had never seen. */

#if defined(VKVM_PANEL_ILI9225)
/*
 * 176x220 exactly, with no window into a larger RAM -- so unlike the ST7735S there is
 * nothing to offset. This also happens to be the RP2350's default canvas, which is why
 * the part is worth having.
 */
#ifndef PANEL_WIDTH
#define PANEL_WIDTH  176
#endif
#ifndef PANEL_HEIGHT
#define PANEL_HEIGHT 220
#endif
#ifndef PANEL_COL_OFFSET
#define PANEL_COL_OFFSET 0
#endif
#ifndef PANEL_ROW_OFFSET
#define PANEL_ROW_OFFSET 0
#endif
#elif defined(VKVM_PANEL_ST7735S)
#ifndef PANEL_WIDTH
#define PANEL_WIDTH  128
#endif
#ifndef PANEL_HEIGHT
#define PANEL_HEIGHT 160
#endif
/* 128x160 inside 132x162: centred across, one row down. The 128x128 and 80x160 variants
 * want different numbers; pass them in. */
#ifndef PANEL_COL_OFFSET
#define PANEL_COL_OFFSET 2
#endif
#ifndef PANEL_ROW_OFFSET
#define PANEL_ROW_OFFSET 1
#endif
#else
#ifndef PANEL_WIDTH
#define PANEL_WIDTH  240
#endif
#ifndef PANEL_HEIGHT
#define PANEL_HEIGHT 320
#endif
/* A smaller panel is a window onto the same controller; these move the window. */
#ifndef PANEL_COL_OFFSET
#define PANEL_COL_OFFSET 0
#endif
#ifndef PANEL_ROW_OFFSET
#define PANEL_ROW_OFFSET 0
#endif
#endif

/*
 * 32 MHz to begin with.
 *
 * These panels are usually run far above their datasheet figure and usually work, but
 * "usually" is not something to discover through a picture that is subtly wrong. Raise it
 * once something correct is on the glass: the ceiling is clk_peri/2, which is 75 MHz here.
 */
/*
 * SPI clock. This is the frame rate ceiling, not a tuning knob: a full 240x320 frame is
 * 153,600 bytes, so 32 MHz caps the panel at about 26 fps and halving it halves that.
 *
 * 32 MHz is inside what an ST7789 is rated for. It is above what an ILI9341's datasheet
 * allows -- it specifies a 66 ns write cycle, about 15 MHz -- yet the modules sold for
 * hobby use almost all run at 32 MHz and above, because the limit is conservative for a
 * write-only stream with no readback. Kept at 32 here for the fps, with the way out below:
 * if the picture tears, shears or shows confetti while the geometry stays right, that is
 * this clock and not the wiring. Rebuild with -DPANEL_BAUD=16000000.
 *
 * ST7735S PANELS DO NOT NEED THE SPEED. A 128x160 frame is 40,960 bytes -- a quarter of a
 * 240x320 one -- so even 16 MHz clears 45 fps, and these modules are the ones most often
 * sold on long flying leads. Lower it first if the picture is wrong.
 */
#ifndef PANEL_BAUD
#define PANEL_BAUD (32 * 1000 * 1000)
#endif

/*
 * UPSIDE DOWN: A PROPERTY OF THE MODULE, NOT OF THE BOARD, AND FIXED IN THE CONTROLLER.
 *
 * The controller die is bonded to the glass by whoever made the module, and which physical
 * corner its scan starts from depends on which way round they mounted it. Two modules with
 * the same controller can disagree. Nothing about the board or the wiring enters into it,
 * so a panel that comes up upside down is not miswired and there is nothing to re-solder.
 *
 * WHY THIS IS NOT DONE DURING THE TRANSFER. It could be: the staging copy already walks
 * every pixel, and rows could be copied in reverse. But these controllers do it for FREE --
 * one register bit changes which corner the address counter starts from and which way it
 * walks. Doing it in software instead would spend the processor on a board where the panel
 * already blocks the VM for 27ms a frame, to reach the same picture.
 *
 *   MIPI DCS parts  MADCTL's MY and MX bits (0x80 | 0x40). Flipping both is 180 degrees.
 *   ILI9225         the entry mode register's ID1 and ID0 (0x20 | 0x10), which set the
 *                   address counter to count down instead of up.
 *
 * AND THE ILI9225 NEEDS ONE MORE THING, which is the whole reason this is an option rather
 * than advice to pass a different register value. With the counter decrementing, the RAM
 * address has to be set to the FAR corner of the window rather than the near one -- so
 * flipping by hand with -DILI9225_ENTRY alone produces a window that fills in the wrong
 * direction from the wrong place. set_window() below reads VKVM_PANEL_FLIP for that.
 *
 * OFFSETS ARE MIRRORED TOO. A panel that is a window onto a larger RAM sits at some offset
 * inside it; flip the scan and the glass is at the offset from the OTHER end. An ST7735S is
 * always in this situation, which is why PANEL_RAM_W/H exist below -- without them a
 * flipped ST7735S would show the right picture shifted by a few pixels, which reads as a
 * wrong offset rather than as a missing mirror.
 */
#ifndef VKVM_PANEL_FLIP
#define VKVM_PANEL_FLIP 0
#endif

/* The controller's own frame memory, which is not always the size of the glass. */
#if defined(VKVM_PANEL_ILI9225)
#define PANEL_RAM_W 176
#define PANEL_RAM_H 220
#elif defined(VKVM_PANEL_ST7735S)
#define PANEL_RAM_W 132
#define PANEL_RAM_H 162
#else
#define PANEL_RAM_W 240
#define PANEL_RAM_H 320
#endif

#if VKVM_PANEL_FLIP
#define PANEL_COL_OFF_EFF (PANEL_RAM_W - PANEL_WIDTH  - (PANEL_COL_OFFSET))
#define PANEL_ROW_OFF_EFF (PANEL_RAM_H - PANEL_HEIGHT - (PANEL_ROW_OFFSET))
#else
#define PANEL_COL_OFF_EFF (PANEL_COL_OFFSET)
#define PANEL_ROW_OFF_EFF (PANEL_ROW_OFFSET)
#endif

#if defined(VKVM_PANEL_ILI9225)
/* Registers this driver uses. The full set is much larger; these are the ones on the
 * path from reset to pixels. */
#define R9225_DRIVER_OUTPUT   0x01
#define R9225_LCD_AC          0x02
#define R9225_ENTRY_MODE      0x03
#define R9225_DISP_CTRL       0x07
#define R9225_BLANK_PERIOD    0x08
#define R9225_FRAME_CYCLE     0x0B
#define R9225_INTERFACE_CTRL  0x0C
#define R9225_OSC_CTRL        0x0F
#define R9225_POWER1          0x10
#define R9225_POWER2          0x11
#define R9225_POWER3          0x12
#define R9225_POWER4          0x13
#define R9225_POWER5          0x14
#define R9225_RAM_ADDR_X      0x20
#define R9225_RAM_ADDR_Y      0x21
#define R9225_GRAM_WRITE      0x22
#define R9225_GATE_SCAN       0x30
#define R9225_VSCROLL_END     0x31
#define R9225_VSCROLL_START   0x32
#define R9225_VSCROLL_POS     0x33
#define R9225_PARTIAL1_POS    0x34
#define R9225_PARTIAL1_START  0x35
#define R9225_WIN_X_END       0x36
#define R9225_WIN_X_START     0x37
#define R9225_WIN_Y_END       0x38
#define R9225_WIN_Y_START     0x39
#endif

/* Commands, from the MIPI DCS set that the other three speak. */
#define CMD_SWRESET 0x01
#define CMD_SLPOUT  0x11
#define CMD_INVON   0x21
#define CMD_DISPON  0x29
#define CMD_CASET   0x2A
#define CMD_RASET   0x2B
#define CMD_RAMWR   0x2C
#define CMD_MADCTL  0x36
#define CMD_COLMOD  0x3A

static int dma_chan = -1;
static int ready;

/*
 * The staging copy, and the transfer that outlives the call that started it.
 *
 * WHY A COPY EXISTS AT ALL ON THIS TARGET
 *
 * The ESP32-S3 got this for free: its panel wants big-endian pixels and MIDP's buffer is
 * native order, so it was already copying every pixel through a staging row and only had
 * to widen it. This driver has no such copy -- it puts the SPI peripheral into 16-bit
 * frame mode and the byte order comes out right untouched -- so here the copy is a real
 * added cost. It is worth paying: about 0.4ms of SRAM-speed memcpy against 19.4ms of wire
 * at 176x220, which is the transfer it lets the VM run through.
 *
 * WHY A COPY AND NOT A SECOND SCREEN BUFFER: MIDP takes the screen pointer once, at
 * startup, and keeps it. Handing it a different buffer per frame would mean changing MIDP,
 * which is the wrong side of the port boundary.
 *
 * ALLOCATED ON THE FIRST FRAME, NOT AT INIT, because the canvas size is not known until
 * then -- vkvm_set_screen_size runs after vkvm_lcd_init -- and sizing this to the PANEL
 * would waste the difference on every board whose canvas is smaller than its glass.
 *
 * IF THE ALLOCATION FAILS THE DRIVER RUNS SYNCHRONOUSLY, which is not a fallback so much
 * as the answer for a board without the room: a Pico 2 at 176x220 has about 42KB free and
 * needs 77KB, and there is nothing to be done about that except a smaller canvas. So the
 * two behaviours are chosen by malloc rather than by a build flag, and the log says which
 * one this board got.
 *
 * THE ONE THING HERE THAT HAS NOT BEEN SEEN ON HARDWARE
 *
 * Returning early leaves CS asserted between frames. A panel acts on clocked bits and the
 * clock is idle, so this should be nothing -- and the next command still gets a clean CS
 * edge, because reap() raises it before write_cmd lowers it again. But some controllers
 * are documented as using the rising edge of CS to terminate a transfer, and this port has
 * no RP2350 board in front of it to find out on.
 *
 * SO THERE IS A WAY OUT THAT IS ONE FLAG: -DVKVM_PANEL_STAGE=0 restores the old behaviour
 * exactly. If a display starts tearing, smearing or dropping the right-hand edge after
 * this change, try that FIRST -- it is a two-minute answer to a question that otherwise
 * looks like a wiring fault.
 */
#ifndef VKVM_PANEL_STAGE
#define VKVM_PANEL_STAGE 1
#endif
static uint16_t *stage;          /* NULL: transfer synchronously */
static size_t    stage_px;
static int       stage_tried;
static int       tx_active;      /* a DMA is running and CS is still low */

/*
 * Finish whatever the last call left running.
 *
 * Every path that touches the bus calls this first. Between frames CS stays asserted and
 * the clock is idle, which the panel does not mind -- it acts on clocked bits, not on the
 * level of a select line.
 */
static void reap(void) {
    if (!tx_active) {
        return;
    }
    /* Both of these wait on hardware with no timeout, which is correct and is also exactly
     * the shape of a hang. Named so a stall report can tell them apart. */
    vkvm_vm_mark("panel reap: DMA");
    dma_channel_wait_for_finish_blocking(dma_chan);
    /* DMA finishing means the FIFO is fed, not that the wire is clear. */
    vkvm_vm_mark("panel reap: SPI drain");
    while (spi_is_busy(VKVM_LCD_SPI)) {
    }
    gpio_put(VKVM_PIN_LCD_CS, 1);
    tx_active = 0;
}

/* Where the canvas sits on the panel, worked out on the first frame. */
static int origin_x, origin_y;

/* Counted so the slice loop can report whether the MIDlet is drawing, which the slice
 * count alone does not say: a VM can be perfectly busy and painting nothing. */
static unsigned long frames;
/*
 * Time the VM loses to the panel.
 *
 * With the transfer overlapped this is the wait for the PREVIOUS frame plus the copy plus
 * the window setup -- not the wire time, which now happens while the VM runs. That is the
 * number worth reporting and it is the same one the ESP32-S3 reports: on that machine the
 * measured share fell from 62% to 10% when the transfer stopped being serial.
 */
static unsigned long long busy_us;
static unsigned long long sent;

unsigned long vkvm_lcd_frames(void) {
    return frames;
}

static void cmd8(void) {
    spi_set_format(VKVM_LCD_SPI, 8, SPI_CPOL_0, SPI_CPHA_0, SPI_MSB_FIRST);
}

static void data16(void) {
    /* See the note at the top: this is what makes the byte order come out right without
     * touching the pixels. */
    spi_set_format(VKVM_LCD_SPI, 16, SPI_CPOL_0, SPI_CPHA_0, SPI_MSB_FIRST);
}

static void write_cmd_bytes(const uint8_t *c, size_t n) {
    reap();
    cmd8();
    gpio_put(VKVM_PIN_LCD_DC, 0);
    gpio_put(VKVM_PIN_LCD_CS, 0);
    spi_write_blocking(VKVM_LCD_SPI, c, n);
    gpio_put(VKVM_PIN_LCD_CS, 1);
}

static void write_cmd(uint8_t c) {
    write_cmd_bytes(&c, 1);
}

static void write_data(const uint8_t *d, size_t n) {
    reap();
    cmd8();
    gpio_put(VKVM_PIN_LCD_DC, 1);
    gpio_put(VKVM_PIN_LCD_CS, 0);
    spi_write_blocking(VKVM_LCD_SPI, d, n);
    gpio_put(VKVM_PIN_LCD_CS, 1);
}

#if defined(VKVM_PANEL_ILI9225)
/*
 * Index then value, both 16 bits. The DC line says which, exactly as it does for a DCS
 * command and its parameters -- only the widths differ.
 */
static void write_reg(uint8_t reg, uint16_t value) {
    uint8_t idx[2], val[2];

    idx[0] = 0x00;                 idx[1] = reg;
    val[0] = (uint8_t) (value >> 8); val[1] = (uint8_t) value;
    write_cmd_bytes(idx, 2);
    write_data(val, 2);
}

/*
 * FOUR REGISTERS FOR THE WINDOW, AND TWO MORE FOR WHERE TO START.
 *
 * A DCS part folds the two together: CASET/RASET define the rectangle and RAMWR resets
 * the counter to its corner. Here the window (0x36-0x39) and the address counter
 * (0x20/0x21) are separate, and the counter must be set AFTER the window -- setting it
 * first and then narrowing the window leaves it outside, and the first pixels land
 * somewhere else. That is the ordering bug this part is known for.
 *
 * Ends before starts, which is the order the datasheet uses and is not arbitrary: the
 * chip latches the pair.
 */
static void set_window(int x, int y, int w, int h) {
    int x0 = x + PANEL_COL_OFF_EFF, x1 = x0 + w - 1;
    int y0 = y + PANEL_ROW_OFF_EFF, y1 = y0 + h - 1;

    write_reg(R9225_WIN_X_END,   (uint16_t) x1);
    write_reg(R9225_WIN_X_START, (uint16_t) x0);
    write_reg(R9225_WIN_Y_END,   (uint16_t) y1);
    write_reg(R9225_WIN_Y_START, (uint16_t) y0);

    /* Where the counter STARTS, which is the near corner going up and the far one going
     * down. Setting it to x0/y0 with a decrementing counter walks straight out of the
     * window and fills nothing anybody can see. */
#if VKVM_PANEL_FLIP
    write_reg(R9225_RAM_ADDR_X, (uint16_t) x1);
    write_reg(R9225_RAM_ADDR_Y, (uint16_t) y1);
#else
    write_reg(R9225_RAM_ADDR_X, (uint16_t) x0);
    write_reg(R9225_RAM_ADDR_Y, (uint16_t) y0);
#endif

    /* Pixels follow as data for this register until the next command. */
    {
        uint8_t idx[2];
        idx[0] = 0x00; idx[1] = R9225_GRAM_WRITE;
        write_cmd_bytes(idx, 2);
    }
}
#else
static void set_window(int x, int y, int w, int h) {
    uint8_t buf[4];
    int x0 = x + PANEL_COL_OFF_EFF, x1 = x0 + w - 1;
    int y0 = y + PANEL_ROW_OFF_EFF, y1 = y0 + h - 1;

    buf[0] = (uint8_t) (x0 >> 8); buf[1] = (uint8_t) x0;
    buf[2] = (uint8_t) (x1 >> 8); buf[3] = (uint8_t) x1;
    write_cmd(CMD_CASET);
    write_data(buf, 4);

    buf[0] = (uint8_t) (y0 >> 8); buf[1] = (uint8_t) y0;
    buf[2] = (uint8_t) (y1 >> 8); buf[3] = (uint8_t) y1;
    write_cmd(CMD_RASET);
    write_data(buf, 4);

    write_cmd(CMD_RAMWR);
}
#endif

/* Send `n` pixels by DMA, waiting for the previous transfer to finish first. */
static void blit(const uint16_t *px, size_t n) {
    dma_channel_config c;

    reap();

    /*
     * Into our own copy, so the VM may draw into its buffer the moment this returns.
     * Without it the DMA would be reading the frame the VM is repainting.
     */
    if (stage != NULL && n <= stage_px) {
        memcpy(stage, px, n * 2);
        px = stage;
    }

    data16();
    gpio_put(VKVM_PIN_LCD_DC, 1);
    gpio_put(VKVM_PIN_LCD_CS, 0);

    c = dma_channel_get_default_config(dma_chan);
    channel_config_set_transfer_data_size(&c, DMA_SIZE_16);
    channel_config_set_dreq(&c, spi_get_dreq(VKVM_LCD_SPI, true));
    channel_config_set_read_increment(&c, true);
    channel_config_set_write_increment(&c, false);
    dma_channel_configure(dma_chan, &c, &spi_get_hw(VKVM_LCD_SPI)->dr, px, n, true);

    /*
     * Left running when it is reading our copy; waited for when it is reading MIDP's.
     *
     * This is the whole of the change. The DMA was always asynchronous hardware -- the CPU
     * never moved these bytes -- but the function waited for it, so the VM was stopped for
     * the wire time anyway. It can only return early once the buffer being read is one
     * nobody else is about to write.
     */
    if (px == stage) {
        tx_active = 1;
        return;
    }
    vkvm_vm_mark("panel blit: DMA");
    dma_channel_wait_for_finish_blocking(dma_chan);
    vkvm_vm_mark("panel blit: SPI drain");
    while (spi_is_busy(VKVM_LCD_SPI)) {
    }
    gpio_put(VKVM_PIN_LCD_CS, 1);
}

/*
 * The one place the two controllers differ.
 *
 * MADCTL's low bits choose rotation and mirroring; bit 3 says whether the panel is wired
 * RGB or BGR. ILI9341 modules are almost always BGR, ST7789 IPS modules almost always RGB,
 * and getting it wrong swaps red and blue -- one bit, not a driver rewrite.
 *
 * Inversion is the other: an IPS ST7789 is built so that INVON is its normal state, while
 * an ILI9341 is normal without it. Sending it to the wrong one turns every colour into its
 * complement, which reads as a pixel-format mistake and is not one.
 */
#if defined(VKVM_PANEL_ILI9341)
#define PANEL_NAME    "ILI9341"
#ifndef PANEL_MADCTL
#define PANEL_MADCTL  0x48      /* portrait, BGR */
#endif
#ifndef PANEL_INVERT
#define PANEL_INVERT  0
#endif
#elif defined(VKVM_PANEL_ILI9225)
/*
 * THE ONE PART HERE THAT IS NOT MIPI DCS.
 *
 * The other three take a command byte and then its parameters. An ILI9225 takes a 16-bit
 * REGISTER INDEX and then a 16-bit VALUE, both with DC marking which is which, and it has
 * no MADCTL: orientation, colour order and the address-counter direction all live in the
 * entry mode register. So write_reg/set_window below are a second command path rather
 * than a variant of the first, and PANEL_MADCTL is deliberately absent -- a value there
 * would be silently meaningless.
 *
 * ILI9225_ENTRY is that register's value. 0x1000 is BGR, which these modules almost
 * always are; 0x0030 makes the counter advance horizontally then vertically, matching the
 * order blit() streams pixels in. Change ENTRY, not MADCTL, if red and blue are swapped.
 */
#define PANEL_NAME    "ILI9225"
#ifndef PANEL_INVERT
#define PANEL_INVERT  0
#endif
#ifndef ILI9225_ENTRY
#define ILI9225_ENTRY 0x1030
#endif


#elif defined(VKVM_PANEL_ST7735S)
/*
 * An ST7735S module is BGR far more often than not, and is TN rather than IPS, so it is
 * normal WITHOUT inversion -- the opposite of the ST7789 below on both counts.
 *
 * Both are one bit and both are wrong on some module somewhere: -DPANEL_MADCTL=0x00 for
 * one whose red and blue are swapped, -DPANEL_INVERT=1 for an IPS variant whose colours
 * come out complemented. Neither symptom is a wiring fault and neither is worth debugging
 * as one.
 */
#define PANEL_NAME    "ST7735S"
#ifndef PANEL_MADCTL
#define PANEL_MADCTL  0x08      /* portrait, BGR */
#endif
#ifndef PANEL_INVERT
#define PANEL_INVERT  0
#endif
#else
#define PANEL_NAME    "ST7789"
#ifndef PANEL_MADCTL
#define PANEL_MADCTL  0x00      /* portrait, RGB */
#endif
#ifndef PANEL_INVERT
#define PANEL_INVERT  1
#endif
#endif

void vkvm_lcd_init(void) {
#if !defined(VKVM_PANEL_ILI9225)
    /* Not declared for the ILI9225: it has neither COLMOD nor MADCTL, and a variable
     * named after a register the part does not have would be a lie the compiler cannot
     * catch. Colour depth and orientation are both in its entry mode register. */
    static const uint8_t colmod = 0x55;     /* 16 bits per pixel */
    static const uint8_t madctl = PANEL_MADCTL ^ (VKVM_PANEL_FLIP ? 0xC0 : 0x00);
#endif

    spi_init(VKVM_LCD_SPI, PANEL_BAUD);
    gpio_set_function(VKVM_PIN_LCD_SCK,  GPIO_FUNC_SPI);
    gpio_set_function(VKVM_PIN_LCD_MOSI, GPIO_FUNC_SPI);

    /* CS and DC are driven by hand: CS has to stay low across a command and its data, and
     * the hardware's own chip select does not do that. */
    gpio_init(VKVM_PIN_LCD_CS);  gpio_set_dir(VKVM_PIN_LCD_CS, GPIO_OUT);
    gpio_put(VKVM_PIN_LCD_CS, 1);
    gpio_init(VKVM_PIN_LCD_DC);  gpio_set_dir(VKVM_PIN_LCD_DC, GPIO_OUT);
    gpio_init(VKVM_PIN_LCD_RST); gpio_set_dir(VKVM_PIN_LCD_RST, GPIO_OUT);


    /*
     * Backlight on PWM, and the level is a build option because it is the largest current
     * in the system by a wide margin.
     *
     * An RP2350 pin is specified for 4mA and can be pushed to 12; a panel module's
     * backlight wants twenty to sixty. Driving it straight from a GPIO therefore runs the
     * pin at or past its limit, and the failure is not immediate -- the pin heats, the
     * module's rail sags, and the controller stops answering. Which is what has been seen:
     * a white screen that a board reset does not fix, because a reset does not remove
     * power from the panel, and that only recovers after the board has been off long
     * enough to cool and discharge.
     *
     * -DVKVM_BL_LEVEL=64 is a quarter brightness and a quarter of the current. If the
     * fault stops at a lower level, the wiring wants a transistor rather than a pin.
     */
#ifndef VKVM_BL_LEVEL
#define VKVM_BL_LEVEL 255
#endif
#if !defined(VKVM_PIN_LCD_BL)
    /*
     * There is no backlight pin, because the module has no backlight pin.
     *
     * The seven-pin ST7789 modules -- GMT020-02-7P is the one in hand -- bring out GND,
     * VCC, SCL, SDA, RES, DC and CS, and nothing else. The backlight is wired to the
     * module's own rail and is lit whenever the panel is powered.
     *
     * Distinct from VKVM_BL_LEVEL=-1 below, which means the pin exists and something else
     * drives it. Here the pin does not exist, so vkvm_pins.h deliberately does not
     * require it and this file must not name it. That rule was already written down there
     * and this driver was not following it.
     */
    printf("[vkvm] panel: no backlight pin on this board (module lights its own)\n");
#elif VKVM_BL_LEVEL < 0
    /*
     * The backlight is not ours to drive.
     *
     * Set VKVM_BL_LEVEL to -1 when the panel's backlight is wired to a rail rather than to
     * this pin. TWO DIFFERENT SITUATIONS ARRIVE HERE:
     *
     *   the module has no BLK pin    Seven-pin ST7789 boards such as GMT020-02-7P bring
     *                                out GND, VCC, SCL, SDA, RES, DC and CS only, and
     *                                light themselves whenever they have power.
     *
     *   the backlight is too much    A module whose backlight wants more current than a
     *                                GPIO can give, driven through a transistor instead.
     *
     * THE WIRE MUST COME OFF THE PIN AS WELL: a pin driven low against a backlight held
     * at 3V3 is the same fault by another route.
     *
     * The pin is left as an input, which is what it is after reset, so nothing here fights
     * whatever the board now does with it.
     */
    printf("[vkvm] panel: backlight NOT driven (wired externally); GP%d left alone\n",
           VKVM_PIN_LCD_BL);
#else
    gpio_set_function(VKVM_PIN_LCD_BL, GPIO_FUNC_PWM);
    {
        uint slice = pwm_gpio_to_slice_num(VKVM_PIN_LCD_BL);
        pwm_set_wrap(slice, 255);
        pwm_set_gpio_level(VKVM_PIN_LCD_BL, VKVM_BL_LEVEL);
        pwm_set_enabled(slice, true);
    }
    printf("[vkvm] panel: backlight %d/255 on GP%d\n", VKVM_BL_LEVEL, VKVM_PIN_LCD_BL);
#endif

    gpio_put(VKVM_PIN_LCD_RST, 0);
    sleep_ms(20);
    gpio_put(VKVM_PIN_LCD_RST, 1);
    sleep_ms(50);

#if defined(VKVM_PANEL_ILI9225)
    /*
     * POWER FIRST, THEN THE PANEL, THEN THE DISPLAY. NOT ONE SEQUENCE THAT CAN BE REORDERED.
     *
     * The rails have to settle before the driver is told to scan, which is what the two
     * sleeps below are for -- they are not padding. An ILI9225 brought up out of order
     * comes back as a white screen or as nothing, with no error anywhere, because there is
     * no readback on this bus.
     *
     * THE VALUES ARE THE DATASHEET'S DEFAULTS AND THEY WORK -- confirmed on hardware
     * 2026-09-15, a Pico 2 driving a 176x220 module with PlanetJump playable at 32 MHz.
     * They were written with no panel to try them on, so this sequence coming up first
     * time is as much luck as care.
     *
     * If a DIFFERENT module stays dark, the power block is still where to look first: it
     * is the part that varies between modules. The register layout does not.
     */
    write_reg(R9225_POWER1, 0x0000);        /* all power blocks off while we set up */
    write_reg(R9225_POWER2, 0x0000);
    write_reg(R9225_POWER3, 0x0000);
    write_reg(R9225_POWER4, 0x0000);
    write_reg(R9225_POWER5, 0x0000);
    sleep_ms(40);

    write_reg(R9225_POWER2, 0x0018);
    write_reg(R9225_POWER3, 0x6121);
    write_reg(R9225_POWER4, 0x006F);
    write_reg(R9225_POWER5, 0x495F);
    write_reg(R9225_POWER1, 0x0800);
    sleep_ms(10);
    write_reg(R9225_POWER2, 0x103B);
    sleep_ms(50);

    write_reg(R9225_DRIVER_OUTPUT,  0x011C);   /* 220 lines, scan direction */
    write_reg(R9225_LCD_AC,         0x0100);
    write_reg(R9225_ENTRY_MODE,
              (uint16_t) (ILI9225_ENTRY ^ (VKVM_PANEL_FLIP ? 0x0030 : 0x0000)));
    write_reg(R9225_DISP_CTRL,      0x0000);   /* display off until the RAM is set up */
    write_reg(R9225_BLANK_PERIOD,   0x0808);
    write_reg(R9225_FRAME_CYCLE,    0x1100);
    write_reg(R9225_INTERFACE_CTRL, 0x0000);
    write_reg(R9225_OSC_CTRL,       0x0D01);
    write_reg(R9225_VSCROLL_END,    0x0000);
    write_reg(R9225_VSCROLL_START,  0x0000);
    write_reg(R9225_VSCROLL_POS,    0x0000);
    write_reg(R9225_PARTIAL1_POS,   (uint16_t) (PANEL_HEIGHT - 1));
    write_reg(R9225_PARTIAL1_START, 0x0000);
    write_reg(R9225_GATE_SCAN,      0x0000);

    /* The whole panel, so that vkvm_lcd_clear below has somewhere to write. */
    set_window(0, 0, PANEL_WIDTH, PANEL_HEIGHT);

    sleep_ms(50);
    write_reg(R9225_DISP_CTRL, 0x1017);        /* display on */
    sleep_ms(50);
#else
    write_cmd(CMD_SWRESET);
    sleep_ms(150);
    write_cmd(CMD_SLPOUT);
    /*
     * A SECOND PLACE THE SETTLING MIGHT BELONG, kept separate from PANEL_SETTLE_MS below
     * because they would fix different faults and only one of them is the real one.
     *
     * If the panel is still bringing its supplies up here, the COLMOD and MADCTL that
     * follow can be latched wrongly -- and a wrong MADCTL exchanges rows and columns,
     * which is one of the few things that would make a 240x320 panel behave as though it
     * were 240 rows tall, permanently, with every other layer correct. That is a
     * hypothesis and is written as one; the delay after DISPON assumes instead that the
     * gate driver is not ready for pixels yet.
     */
#ifndef PANEL_SLPOUT_MS
#define PANEL_SLPOUT_MS 120
#endif
    sleep_ms(PANEL_SLPOUT_MS);
    write_cmd(CMD_COLMOD);
    write_data(&colmod, 1);
    write_cmd(CMD_MADCTL);
    write_data(&madctl, 1);
#if PANEL_INVERT
    write_cmd(CMD_INVON);       /* normal for an IPS ST7789; wrong for an ILI9341 */
    sleep_ms(10);
#endif
    write_cmd(CMD_DISPON);
    sleep_ms(120);
#endif

    /*
     * A KNOB, NOT A FIX. Zero by default.
     *
     * An ST7789V here renders the top 240 rows of 320 and nothing below, for the whole
     * session rather than the first frame, and this is where a first attempt at curing it
     * lived. IT DOES NOT CURE IT: 500ms was tried and failed, then 4000ms, and the symptom
     * is unchanged. Whatever is wrong, it is not that the panel wants longer between
     * DISPON and the first pixels.
     *
     * The delay stays because it is how the question gets answered -- a build whose only
     * difference is a wait, in a chosen place, with a chosen length -- and it is zero by
     * default because shipping half a second of boot for something that demonstrably does
     * not work is worse than shipping nothing.
     *
     * What IS still standing, and what is not:
     *
     *   ruled out   the transfer. Instrumented: MIDP asks for rows 0..319 of 320 and all
     *               five chunks are queued (68+68+68+48 rows = exactly 153,600 bytes)
     *   ruled out   the canvas. MIDP reports 240x320
     *   ruled out   "the panel wants more time before the first frame", by this knob
     *   open        the two builds that DID render 320 rows both did something after the
     *               initial vkvm_lcd_clear() -- one a full-frame write, one a four-second
     *               wait -- and both also differed in a second way, so neither is isolated
     *
     * See docs/SETUP.md, which is kept honest about which of these are measurements.
     */
#ifndef PANEL_SETTLE_MS
#define PANEL_SETTLE_MS 0
#endif
    sleep_ms(PANEL_SETTLE_MS);

#ifdef VKVM_PANEL_WARMUP_MS
    /* An EXTRA wait on top of PANEL_SETTLE_MS, for finding out whether a panel that
     * misbehaves wants still longer. This is how the settle time was found. */
    printf("[vkvm] panel: warm-up wait %d ms before the first frame\n",
           VKVM_PANEL_WARMUP_MS);
    sleep_ms(VKVM_PANEL_WARMUP_MS);
#endif

    dma_chan = dma_claim_unused_channel(true);
    ready = 1;
    /* ASSUMED, not probed: an ST7789 has 240x320 of RAM whether the glass is 240x320,
     * 240x240 or 170x320. See docs/SETUP.md. */
    printf("[vkvm] panel %s %dx%d at +%d+%d, %d MHz (assumed, not probed)\n", PANEL_NAME,
           PANEL_WIDTH, PANEL_HEIGHT, PANEL_COL_OFFSET, PANEL_ROW_OFFSET,
           PANEL_BAUD / 1000000);
#if defined(SCREEN_W) && defined(SCREEN_H)
    if (SCREEN_W > PANEL_WIDTH || SCREEN_H > PANEL_HEIGHT) {
        printf("[vkvm] panel: ** THE CANVAS IS BIGGER THAN THE PANEL ** canvas %dx%d, "
               "panel %dx%d -- the difference will never be seen\n",
               SCREEN_W, SCREEN_H, PANEL_WIDTH, PANEL_HEIGHT);
    }
#endif

    vkvm_lcd_clear(0x0000);
}

void vkvm_lcd_clear(uint16_t colour) {
    static uint16_t row[PANEL_WIDTH];
    int y;

    if (!ready) {
        return;
    }
    for (y = 0; y < PANEL_WIDTH; y++) {
        row[y] = colour;
    }
    set_window(0, 0, PANEL_WIDTH, PANEL_HEIGHT);
    for (y = 0; y < PANEL_HEIGHT; y++) {
        blit(row, PANEL_WIDTH);
    }
}

void vkvm_lcd_present(const uint16_t *pixels, int width, int height,
                      int yStart, int yEnd, void *user) {
    uint64_t t0;

    (void) user;
    if (!ready || pixels == NULL || width <= 0 || height <= 0) {
        return;
    }

    /*
     * The canvas is centred, because it is smaller than the panel and has to be: this
     * board's RAM does not stretch to a 240x320 frame buffer alongside the VM's pool. A
     * J2ME screen in the middle of a larger one is also what the shape of these
     * applications expects -- they were written for a panel of exactly this size.
     */
    origin_x = (PANEL_WIDTH  - width)  / 2;
    origin_y = (PANEL_HEIGHT - height) / 2;
    if (origin_x < 0) { origin_x = 0; }
    if (origin_y < 0) { origin_y = 0; }

    if (yStart < 0)       { yStart = 0; }
    if (yEnd >= height)   { yEnd = height - 1; }
    if (yEnd < yStart)    { return; }

    /*
     * What was asked for. Off by default; the first thing to turn on when a panel shows
     * part of a picture, because it separates "MIDP never asked for those rows" from "we
     * asked and they did not arrive". Same option and same wording as the ESP32-S3 driver
     * so that one document describes both.
     */
    if (VKVM_PANEL_TRACE_FRAMES > 0 && frames < (unsigned long) VKVM_PANEL_TRACE_FRAMES) {
        /* frames is incremented later in this function, so +1 makes the numbering match
         * the ESP32-S3 driver's and therefore the examples in docs/SETUP.md. */
        printf("[vkvm] panel: frame %lu rows %d..%d of %d, %dx%d at +%d+%d\n",
               frames + 1, yStart, yEnd, height, width, yEnd - yStart + 1,
               origin_x, origin_y);
    }

    /*
     * Only the rows MIDP says changed.
     *
     * This is the whole reason the interface carries yStart and yEnd, and it is worth
     * respecting: MIDP repaints small rectangles, so a typical update is a fraction of the
     * screen. Sending everything would be correct and would cost the bus a hundred times
     * more than it needs.
     */
    frames++;
    /*
     * The staging buffer, sized to the canvas the first time one arrives. See the note
     * where it is declared for why this is not done in vkvm_lcd_init.
     */
    if (!stage_tried) {
        stage_tried = 1;
#if VKVM_PANEL_STAGE
        /*
         * TAKE WHAT THERE IS, RATHER THAN ALL OR NOTHING.
         *
         * This asked for a whole frame and gave up entirely when it could not have one.
         * On a Pico 2 with audio that means every transfer blocks the VM -- 19ms at 32MHz
         * for 176x220 -- which is not a failure but is the difference between a board that
         * feels alive and one that looks hung.
         *
         * A partial buffer is worth having because blit() already decides PER TRANSFER: it
         * stages when the rectangle fits and waits when it does not. MIDP repaints small
         * rectangles most of the time, and every one that fits is a transfer the VM does
         * not sit through.
         *
         * Halving until it fits is what the ESP32-S3 port does with its DMA slots, for the
         * same reason and after the same mistake. The floor is 8KB.
         */
        {
            size_t want = (size_t) width * height * 2;

            while (want >= 8192) {
                stage = malloc(want);
                if (stage != NULL) {
                    stage_px = want / 2;
                    break;
                }
                want /= 2;
            }
        }
#else
        printf("[vkvm] panel: staging disabled at build time (VKVM_PANEL_STAGE=0)\n");
#endif
        if (stage != NULL) {
            printf("[vkvm] panel: %u KB of staging, %u%% of a frame -- rectangles that "
                   "fit do not block the VM\n",
                   (unsigned) (stage_px * 2 / 1024),
                   (unsigned) (stage_px * 100 / ((size_t) width * height)));
        } else {
            stage_px = 0;
            printf("[vkvm] panel: no room for even 8 KB of staging; every transfer "
                   "blocks the VM\n");
        }
    }
    /*
     * Timed around the whole update rather than each row: one pair of timestamps per frame
     * instead of hundreds, so the measurement does not distort what it measures.
     */
    t0 = time_us_64();
    /*
     * ONE TRANSFER FOR THE WHOLE RECTANGLE, not one per row.
     *
     * The rows of a dirty rectangle are already contiguous in MIDP's buffer -- row y is at
     * pixels + y*width and is width long -- and the window set below makes the panel wrap
     * at the right edge by itself. So the loop that used to be here was starting, waiting
     * for and tearing down a DMA transfer two hundred times per frame to send what one
     * transfer sends, and paying the per-transfer wait each time.
     *
     * That was worth more than it looks: at 176x220 the setup and the two waits happened
     * 220 times a frame. Merging them is a win on its own, before anything overlaps.
     */
    set_window(origin_x, origin_y + yStart, width, yEnd - yStart + 1);
    blit(pixels + (size_t) yStart * width, (size_t) width * (yEnd - yStart + 1));
    busy_us += time_us_64() - t0;
    sent    += (unsigned long long) width * (yEnd - yStart + 1) * 2;

    /*
     * THE FIRST FRAME, TIMED AND SAID.
     *
     * Without staging the VM waits for the wire, and at 32MHz a full 176x220 frame is about
     * 19ms. A MIDlet that repaints continuously -- which any spinner does -- then spends
     * almost all of its time in here, and from a serial cable that is indistinguishable
     * from a board that has stopped. It was reported as "seems stuck", and the honest
     * answer at the time was that nothing on the board could tell the two apart.
     *
     * The periodic report answers it eventually, but "eventually" is 2,000 slices, which at
     * this rate is most of a minute. One line on the first frame is immediate, and it turns
     * the question into arithmetic: 19,000us per frame is slow, and no second line at all
     * means the transfer never finished.
     */
    if (frames == 1) {
        printf("[vkvm] panel: first frame %llu us for %d rows (%u KB at %d MHz)\n",
               busy_us, yEnd - yStart + 1,
               (unsigned) ((size_t) width * (yEnd - yStart + 1) * 2 / 1024),
               PANEL_BAUD / 1000000);
    }
}

void vkvm_lcd_stats(unsigned long long *out_us, unsigned long long *out_bytes) {
    if (out_us    != NULL) { *out_us    = busy_us; }
    if (out_bytes != NULL) { *out_bytes = sent; }
}
