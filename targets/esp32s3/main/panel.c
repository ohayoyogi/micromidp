/*
 * An ST7789 or ILI9341 panel on SPI2, fed by ESP-IDF's SPI master.
 *
 * The same driver as targets/rp2350/src/panel.c and for the same reason: at run time both
 * controllers speak the MIPI DCS set -- CASET, RASET, RAMWR, COLMOD, MADCTL -- so what
 * differs between them is the sequence that wakes the panel and two defaults, and what
 * differs between an RP2350 and an ESP32-S3 is only which SPI API says "send these bytes".
 * The logic below is a transliteration; if one of them gains a fix, the other wants it.
 *
 * WHAT IS NOT SHARED WITH THE RP2350 VERSION
 *
 * The transfer. There the driver drives DMA itself and waits for it; here esp_lcd's own
 * layer is not used either, but ESP-IDF's spi_device_transmit already queues and blocks,
 * and it handles the DMA descriptors. The consequence is the same one the RP2350 file
 * documents at length: the frame buffer is MIDP's and there is exactly one of it, so the
 * transfer has to finish before the VM may draw again.
 */

#include <string.h>

#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_rom_sys.h"
#include "esp_err.h"
#include "esp_memory_utils.h"
#include "esp_log.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"

#include "vkvm_lcd.h"
#include "vkvm_font.h"
#include "vkvm_pins.h"

/*
 * Which controller.
 *
 *   ILI9341   always 240x320
 *   ST7789    240x320, and 240x240 / 170x320 as windows onto the same controller
 *   ST7735S   132x162 of RAM behind a 128x160, 128x128 or 80x160 panel
 *
 * ST7735S IS THE ONE WHERE THE OFFSET IS NOT OPTIONAL, because no panel is 132x162. The
 * position of the glass inside that RAM belongs to the module rather than to the chip and
 * the vendors do not agree on it; the defaults below are the common 128x160 case and are
 * a starting point, not an answer. A wrong one is a band of noise along one edge with the
 * rest of the picture correct.
 */
#if !defined(VKVM_PANEL_ILI9341) && !defined(VKVM_PANEL_ST7789) && \
    !defined(VKVM_PANEL_ST7735S)
#define VKVM_PANEL_ILI9341 1
#endif

#if defined(VKVM_PANEL_ST7735S)
#ifndef PANEL_WIDTH
#define PANEL_WIDTH  128
#endif
#ifndef PANEL_HEIGHT
#define PANEL_HEIGHT 160
#endif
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

/* 240x240 and 170x320 panels sit at an offset inside the controller's 240x320. */
#ifndef PANEL_COL_OFFSET
#define PANEL_COL_OFFSET 0
#endif
#ifndef PANEL_ROW_OFFSET
#define PANEL_ROW_OFFSET 0
#endif
#endif  /* VKVM_PANEL_ST7735S */

/*
 * SPI clock. This is the frame rate ceiling, not a tuning knob: a full 240x320 frame is
 * 153,600 bytes, so 40 MHz caps the panel near 32 fps.
 *
 * 40 MHz is available here and was not on the RP2350 because the three fast lines are on
 * SPI2's IO_MUX pins (see the board header). Routed through the GPIO matrix instead, the
 * ceiling drops to about 40 MHz with added skew, and this would have to come down.
 *
 * If the picture tears or shows confetti while the geometry stays correct, that is this
 * clock and not the wiring.
 */
/*
 * Set at build time: -DVKVM_PANEL_MHZ=80. 40 is the safe default.
 *
 * 80 is the IO_MUX ceiling on an ESP32-S3 and the reason the display was put on the
 * analog header. Whether it survives the wiring is a separate question -- jumper leads
 * at 80MHz are optimistic -- and the failure is cosmetic and obvious: confetti or tearing
 * with the geometry still correct.
 */
#ifndef PANEL_BAUD
#define PANEL_BAUD (40 * 1000 * 1000)
#endif

#define CMD_SWRESET 0x01
#define CMD_SLPOUT  0x11
#define CMD_INVON   0x21
#define CMD_DISPON  0x29
#define CMD_CASET   0x2A
#define CMD_RASET   0x2B
#define CMD_RAMWR   0x2C
#define CMD_MADCTL  0x36
#define CMD_COLMOD  0x3A

/*
 * The one place the two controllers differ.
 *
 * MADCTL's bit 3 says whether the panel is wired RGB or BGR; getting it wrong swaps red
 * and blue. Inversion is the other: an IPS ST7789 is built so INVON is its normal state,
 * an ILI9341 is normal without it, and sending it to the wrong one turns every colour into
 * its complement -- which reads as a pixel-format mistake and is not one.
 */
#if defined(VKVM_PANEL_ILI9341)
#define PANEL_NAME    "ILI9341"
#define PANEL_MADCTL  0x48      /* portrait, BGR */
#define PANEL_INVERT  0
#elif defined(VKVM_PANEL_ST7735S)
/* BGR far more often than not, and TN rather than IPS -- so normal WITHOUT inversion,
 * which is the opposite of the ST7789 below on both counts. Both are one bit and both are
 * wrong on some module somewhere: -DPANEL_MADCTL=0x00 if red and blue are swapped,
 * -DPANEL_INVERT=1 for an IPS variant whose colours come out complemented. */
#define PANEL_NAME    "ST7735S"
#define PANEL_MADCTL  0x08      /* portrait, BGR */
#ifndef PANEL_INVERT
#define PANEL_INVERT  0
#endif
#else
#define PANEL_NAME    "ST7789"
#define PANEL_MADCTL  0x00      /* portrait, RGB */
#define PANEL_INVERT  1
#endif

static const char       *TAG = "panel";
static spi_device_handle_t dev;
static int               ready;
static unsigned long     frames;
static unsigned long long busy_us;   /* time inside the transfer, not around it */
static unsigned long long sent;
static int               origin_x, origin_y;

static void write_cmd(uint8_t cmd) {
    spi_transaction_t t = {0};

    gpio_set_level(VKVM_PIN_LCD_DC, 0);
    t.length    = 8;
    t.tx_buffer = &cmd;
    spi_device_polling_transmit(dev, &t);
}

static void write_data(const uint8_t *data, size_t n) {
    spi_transaction_t t = {0};

    if (n == 0) {
        return;
    }
    gpio_set_level(VKVM_PIN_LCD_DC, 1);
    t.length    = n * 8;
    t.tx_buffer = data;
    spi_device_polling_transmit(dev, &t);
}

static void set_window(int x, int y, int w, int h) {
    uint8_t buf[4];
    int     x0 = x + PANEL_COL_OFFSET, x1 = x0 + w - 1;
    int     y0 = y + PANEL_ROW_OFFSET, y1 = y0 + h - 1;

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

/*
 * Pixels, byte-swapped.
 *
 * The panel takes each 16-bit pixel high byte first; the frame buffer is little-endian
 * 16-bit words. The RP2350 driver avoids the swap by putting its SPI peripheral into
 * 16-bit frame mode, which this one cannot do -- ESP-IDF's SPI master is byte-oriented --
 * so the swap happens here, into a staging buffer sized to one row.
 */
/* The old path, kept for when there is no staging buffer. */
static void blit_sync(const uint16_t *px, size_t n) {
    static uint16_t row[PANEL_WIDTH];
    spi_transaction_t t = {0};
    size_t i;

    if (n > PANEL_WIDTH) {
        n = PANEL_WIDTH;
    }
    for (i = 0; i < n; i++) {
        row[i] = (uint16_t) ((px[i] >> 8) | (px[i] << 8));
    }
    gpio_set_level(VKVM_PIN_LCD_DC, 1);
    t.length    = n * 16;
    t.tx_buffer = row;
    spi_device_transmit(dev, &t);
}

/*
 * THE TRANSFER, ASYNCHRONOUS AND IN ONE PIECE.
 *
 * Two things were wrong with sending it a row at a time and waiting for each.
 *
 * The obvious one: 320 blocking transactions per full frame, each with the driver's own
 * setup and completion cost, and the VM stopped for all of it. Measured on hardware, the
 * transfer is 62% of a full-screen frame at 240x320 and it is serial with everything else
 * -- doubling the SPI clock bought 41% and confirmed both halves of that (docs/STATUS.md).
 * The clock cannot be doubled, because the picture breaks; overlapping it costs nothing
 * electrical and has the same ceiling.
 *
 * The less obvious one: the byte swap had to happen anyway. The panel wants big-endian
 * 16-bit pixels and MIDP's buffer is native order, so every pixel was already being copied
 * through a staging row. Making that staging area a whole frame instead of one row turns a
 * cost we were paying into the thing that makes the transfer safe to leave running: the
 * DMA reads OUR copy, so the VM may draw into its own buffer immediately.
 *
 * WHY A COPY AND NOT A SECOND SCREEN BUFFER
 *
 * MIDP takes the screen pointer once, at startup, and keeps it. Handing it a different
 * buffer per frame would mean changing MIDP, which is the wrong side of the port boundary
 * -- and the copy is not the expensive part. It runs at memory speed while the thing it
 * replaces runs at 40MHz down a wire.
 */
/*
 * ONE TRANSACTION CANNOT CARRY A FRAME. TWO DIFFERENT LIMITS, AND THE FIRST ATTEMPT
 * CONFLATED THEM.
 *
 * max_transfer_sz in the bus config is how much DMA descriptor space to reserve; setting
 * it to a frame is right and necessary. The per-transaction ceiling is a separate,
 * smaller thing: the hardware's length register is 18 bits, so
 * SPI_LL_DMA_MAX_BIT_LEN = 1 << 18 bits = 32,768 bytes (hal/esp32s3/spi_ll.h). A 240x320
 * frame is 153,600 and the driver refused it, five times a second:
 *
 *     E spi_master: check_trans_valid(1098): txdata transfer > hardware max supported len
 *
 * So the frame goes as several queued transactions. They are all queued before returning,
 * which is what matters -- the VM resumes while the whole sequence drains, not between
 * chunks.
 */
/*
 * How many frames to describe on the way out.
 *
 * Off by default -- it is startup noise once the panel is known good -- but the first
 * thing to turn on when a panel shows part of a picture, because it separates "MIDP never
 * asked for those rows" from "we asked and they did not arrive". That distinction took
 * three hardware round trips to make once.
 */
#ifndef VKVM_PANEL_TRACE_FRAMES
#define VKVM_PANEL_TRACE_FRAMES 0
#endif

/*
 * Microseconds between the window command and the pixel data, and for how many frames.
 * GAP_FRAMES 0 means every frame. See the note at the point of use.
 */
#ifndef VKVM_PANEL_WINDOW_GAP_US
#define VKVM_PANEL_WINDOW_GAP_US 0
#endif
#ifndef VKVM_PANEL_GAP_FRAMES
#define VKVM_PANEL_GAP_FRAMES 20
#endif

#define TX_MAX_BYTES  32768u
#define TX_CHUNKS     (((PANEL_WIDTH * PANEL_HEIGHT * 2) + TX_MAX_BYTES - 1) / TX_MAX_BYTES)

/*
 * Chunk-sized staging, in internal DMA memory. See the note in vkvm_lcd_init().
 */
#define STAGE_BUFS TX_CHUNKS
static uint16_t *stages[STAGE_BUFS];
static int       stage_n;        /* how many were actually allocated */
static size_t    stage_px;       /* pixels one of them holds */
static int       tx_queued;      /* transactions queued and not yet reaped */

/*
 * Counters, reported from the slice loop rather than from here.
 *
 * Printing inside vkvm_lcd_present is what made this bug unmeasurable: the trace CHANGED
 * THE OUTCOME, so every reading taken with it on described a different machine. These are
 * plain adds, and main.c prints them where nothing about the transfer can notice.
 */
static unsigned long tx_total;      /* chunks queued, ever */
static unsigned long tx_fail;       /* spi_device_queue_trans said no */
static unsigned long tx_reaped;     /* results collected */
static unsigned long tx_short;      /* frames that queued fewer chunks than they needed */
/* The reason the driver gave, so the next question is not another guess. */
static esp_err_t     tx_last_err = ESP_OK;
static int           tx_fail_at  = -1;   /* which chunk index refused, first time it did */
static spi_transaction_t txs[TX_CHUNKS];

/*
 * Wait for everything queued last time. Returns the microseconds spent waiting, which is
 * the only part of the transfer the VM still pays for -- and therefore the number that has
 * to be reported now that the rest of it overlaps.
 *
 * Every queued transaction must be reaped, not just the last: the driver hands them back
 * one at a time and the descriptors are reused next frame.
 */
static int64_t reap(void) {
    spi_transaction_t *done;
    int64_t            t0;
    int                i;

    if (tx_queued == 0) {
        return 0;
    }
    t0 = esp_timer_get_time();
    for (i = 0; i < tx_queued; i++) {
        spi_device_get_trans_result(dev, &done, portMAX_DELAY);
        tx_reaped++;
    }
    tx_queued = 0;
    return esp_timer_get_time() - t0;
}

#ifdef VKVM_PANEL_TEST
static void panel_test_pattern(void);   /* defined below, next to the frame counter */
#endif

void vkvm_lcd_init(void) {
    static const uint8_t colmod = 0x55;     /* 16 bits per pixel */
    static const uint8_t madctl = PANEL_MADCTL;
    esp_err_t err;

    spi_bus_config_t bus = {
        .mosi_io_num     = VKVM_PIN_LCD_MOSI,
        .miso_io_num     = -1,              /* nothing reads the panel back */
        .sclk_io_num     = VKVM_PIN_LCD_SCK,
        .quadwp_io_num   = -1,
        .quadhd_io_num   = -1,
        /*
         * A whole frame, not a row. The transfer is queued in one piece now, and this is
         * the ceiling the driver enforces on a single transaction -- leaving it at a row
         * makes spi_device_queue_trans refuse the big one, which would fall back to the
         * slow path silently.
         */
        .max_transfer_sz = PANEL_WIDTH * PANEL_HEIGHT * 2,
    };
    spi_device_interface_config_t cfg = {
        .clock_speed_hz = PANEL_BAUD,
        .mode           = 0,
        .spics_io_num   = VKVM_PIN_LCD_CS,
        /* Enough for a whole frame's worth of chunks to be in flight at once, which is
         * the point: the VM resumes once they are all queued. */
        .queue_size     = TX_CHUNKS + 2,
    };

    gpio_config_t out = {
        .pin_bit_mask = (1ULL << VKVM_PIN_LCD_DC) |
                        (1ULL << VKVM_PIN_LCD_RST)
#ifdef VKVM_PIN_LCD_BL
                        | (1ULL << VKVM_PIN_LCD_BL)
#endif
                        ,
        .mode         = GPIO_MODE_OUTPUT,
    };
    gpio_config(&out);

    err = spi_bus_initialize(VKVM_LCD_SPI_HOST, &bus, SPI_DMA_CH_AUTO);
    if (err != ESP_OK) {
        printf("[vkvm] panel: spi_bus_initialize: %s\n", esp_err_to_name(err));
        return;
    }
    err = spi_bus_add_device(VKVM_LCD_SPI_HOST, &cfg, &dev);
    if (err != ESP_OK) {
        printf("[vkvm] panel: spi_bus_add_device: %s\n", esp_err_to_name(err));
        return;
    }
    /*
     * The staging buffer the DMA reads from. See the note above blit_sync().
     *
     * Internal DMA-capable memory first: on this chip the SPI DMA can reach PSRAM, but
     * internal is the arrangement with no cache-coherence question in it, and a frame is
     * 150KB against roughly 270KB free. PSRAM second, because a working overlap out of
     * PSRAM beats no overlap. Neither, and the old row-at-a-time path stands -- correct,
     * just as slow as before.
     */
    /*
     * AS MANY CHUNK SLOTS AS INTERNAL DMA MEMORY ALLOWS, AND NONE IN PSRAM.
     *
     * The first version staged a whole frame in PSRAM. spi_master then refused chunk 2 of
     * every frame with ESP_ERR_NO_MEM: when a transaction's buffer is not DMA-capable it
     * allocates a temporary internal one and copies -- 32KB per chunk -- and holds it
     * until the result is fetched. Five chunks are queued before anything is reaped, so a
     * frame wanted 160KB of internal RAM against about 130KB free. One chunk landed,
     * which is 68 rows, which is what was on the glass. Asking esp_ptr_dma_ext_capable()
     * did not help: it answers true for that allocation and the driver copies anyway.
     *
     * HOW MANY SLOTS MATTERS, MEASURED. With two, a frame has to wait mid-way for a slot
     * to come free, and the overlap this path exists for is halved: IMG fell from 30.2 to
     * 23.5 fps and TEXT from 30.0 to 21.0 against the same bench. With a slot per chunk
     * nothing waits until the next frame. So take as many as will fit and say how many --
     * the count is the difference between "correct" and "correct and as fast as it was".
     */
    stage_px = TX_MAX_BYTES / 2;            /* pixels one slot holds */
    {
        int want;

        for (want = TX_CHUNKS; want >= 1; want--) {
            uint16_t *base = heap_caps_malloc((size_t) want * TX_MAX_BYTES,
                                              MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
            if (base != NULL) {
                int k;

                for (k = 0; k < want; k++) {
                    stages[k] = base + (size_t) k * stage_px;
                }
                stage_n = want;
                break;
            }
        }
    }
    if (stage_n >= (int) TX_CHUNKS) {
        printf("[vkvm] panel: async, %d x %u KB staging in internal DMA RAM "
               "(a slot per chunk; nothing waits mid-frame)\n",
               stage_n, (unsigned) (TX_MAX_BYTES / 1024));
    } else if (stage_n > 0) {
        printf("[vkvm] panel: async, %d x %u KB staging (of %u chunks per frame) -- "
               "frames will wait mid-way\n",
               stage_n, (unsigned) (TX_MAX_BYTES / 1024), (unsigned) TX_CHUNKS);
    } else {
        stage_px = 0;
        printf("[vkvm] panel: NO staging buffer -- transfer stays synchronous "
               "and the VM waits for it. Correct, and slower.\n");
    }

    ready = 1;

    /* Reset, then the wake-up sequence. */
    gpio_set_level(VKVM_PIN_LCD_RST, 0);
    vTaskDelay(pdMS_TO_TICKS(20));
    gpio_set_level(VKVM_PIN_LCD_RST, 1);
    vTaskDelay(pdMS_TO_TICKS(120));

    write_cmd(CMD_SWRESET);
    vTaskDelay(pdMS_TO_TICKS(150));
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
    vTaskDelay(pdMS_TO_TICKS(PANEL_SLPOUT_MS));
    write_cmd(CMD_COLMOD);
    write_data(&colmod, 1);
    write_cmd(CMD_MADCTL);
    write_data(&madctl, 1);
#if PANEL_INVERT
    write_cmd(CMD_INVON);       /* normal for an IPS ST7789; wrong for an ILI9341 */
    vTaskDelay(pdMS_TO_TICKS(10));
#endif
    write_cmd(CMD_DISPON);
    vTaskDelay(pdMS_TO_TICKS(120));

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
    vTaskDelay(pdMS_TO_TICKS(PANEL_SETTLE_MS));

#ifdef VKVM_PIN_LCD_BL
    /* The backlight last: a panel lit before it has been initialised shows noise, which
     * looks like a fault and is only the uninitialised RAM of the controller. A board
     * without this pin ties the backlight to 3V3 and sees that noise at power-on. */
    gpio_set_level(VKVM_PIN_LCD_BL, 1);
#endif

    /*
     * ASSUMED, not probed. None of these controllers report their panel size -- an ST7789
     * has 240x320 of RAM whether the glass is 240x320, 240x240 or 170x320 -- so this line
     * says what the BUILD believes. If it disagrees with the module, the picture is
     * correct as far as the glass goes and simply absent below it, with nothing anywhere
     * saying so. Hence printing it.
     */
    printf("[vkvm] panel %s %dx%d at +%d+%d, %d MHz on SPI2 (assumed, not probed)\n",
           PANEL_NAME, PANEL_WIDTH, PANEL_HEIGHT,
           PANEL_COL_OFFSET, PANEL_ROW_OFFSET, PANEL_BAUD / 1000000);

    /*
     * Does the canvas fit the glass?
     *
     * These are two independent build options -- VKVM_SCREEN sizes the J2ME canvas,
     * VKVM_PANEL_W/H describe the module -- and nothing connected them. A canvas taller
     * than the panel draws perfectly, transfers perfectly, and is invisible below the
     * glass, so the failure appears as content that "is not there": an application list
     * whose last entries cannot be selected, a MIDlet whose lower half is missing. There
     * is no way to tell that from the code being wrong.
     *
     * Reported rather than clamped. Clamping would silently change the geometry the MIDlet
     * was told about, and the right answer is usually to pick a canvas that fits.
     */
#if defined(SCREEN_W) && defined(SCREEN_H)
    if (SCREEN_W > PANEL_WIDTH || SCREEN_H > PANEL_HEIGHT) {
        printf("[vkvm] panel: ** THE CANVAS IS BIGGER THAN THE PANEL ** "
               "canvas %dx%d, panel %dx%d -- %d row(s) and %d column(s) will never be "
               "seen. Build with VKVM_SCREEN=%dx%d, or say what the module really is "
               "with VKVM_PANEL_W / VKVM_PANEL_H.\n",
               SCREEN_W, SCREEN_H, PANEL_WIDTH, PANEL_HEIGHT,
               SCREEN_H > PANEL_HEIGHT ? SCREEN_H - PANEL_HEIGHT : 0,
               SCREEN_W > PANEL_WIDTH  ? SCREEN_W - PANEL_WIDTH  : 0,
               PANEL_WIDTH, PANEL_HEIGHT);
    }
#endif

    /*
     * What the hardware actually settled on, not what was asked for.
     *
     * The driver picks a divider off the source clock, so a request of 80MHz can quietly
     * become 40 -- and then two builds meant to differ would produce the same frame rate
     * and the comparison would say the clock does not matter. It would be the report that
     * was wrong, not the conclusion.
     */
    /*
     * PRINTED WITH printf, NOT ESP_LOGI, AND THAT IS THE POINT.
     *
     * This line was added precisely to catch a requested clock the hardware did not take,
     * and then it did not reach the person holding the board -- their console shows the
     * [vkvm] lines and not the ESP-IDF log. So a 60MHz build was flashed, ran at 40, and
     * produced a benchmark identical to the 40MHz one in all six phases; the reason was
     * sitting in a log line nobody could see.
     *
     * The SPI clock comes from an 80MHz source through an integer divider, so the
     * available frequencies are 80, 40, 26.7, 20 ... There is nothing between 40 and 80.
     */
    {
        int khz = 0;

        if (spi_device_get_actual_freq(dev, &khz) == ESP_OK) {
            printf("[vkvm] panel: SPI asked for %d MHz, RUNNING AT %d.%03d MHz%s\n",
                   PANEL_BAUD / 1000000, khz / 1000, khz % 1000,
                   (khz / 1000 != PANEL_BAUD / 1000000) ? "  <-- NOT WHAT WAS ASKED" : "");
        }
    }

    vkvm_lcd_clear(0x0000);
#ifdef VKVM_PANEL_TEST
    panel_test_pattern();
#endif
    /*
     * An EXTRA wait, on top of PANEL_SETTLE_MS, for finding out whether a panel that
     * misbehaves wants still longer. This is how the settle time above was found: a build
     * whose only difference from a broken one was a wait, with no drawing in it.
     */
#ifdef VKVM_PANEL_WARMUP_MS
    printf("[vkvm] panel: warm-up wait %d ms before the first frame\n",
           VKVM_PANEL_WARMUP_MS);
    vTaskDelay(pdMS_TO_TICKS(VKVM_PANEL_WARMUP_MS));
#endif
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
    /* Nothing may be in flight before this touches the bus. */
    reap();
    set_window(0, 0, PANEL_WIDTH, PANEL_HEIGHT);
    for (y = 0; y < PANEL_HEIGHT; y++) {
        blit_sync(row, PANEL_WIDTH);
    }
}

void vkvm_lcd_present(const uint16_t *pixels, int width, int height,
                      int yStart, int yEnd, void *user) {
    int y;

    (void) user;
    if (!ready || pixels == NULL || width <= 0 || height <= 0) {
        return;
    }

    /*
     * The canvas is centred. It is smaller than the panel because these applications were
     * written for a screen of about this size, not because the buffer could not be bigger
     * -- on this board it comes from PSRAM.
     */
    origin_x = (PANEL_WIDTH  - width)  / 2;
    origin_y = (PANEL_HEIGHT - height) / 2;
    if (origin_x < 0) { origin_x = 0; }
    if (origin_y < 0) { origin_y = 0; }

    if (yStart < 0)     { yStart = 0; }
    if (yEnd >= height) { yEnd = height - 1; }
    if (yEnd < yStart)  { return; }

    /*
     * Only the rows MIDP says changed. This is the whole reason the interface carries
     * yStart and yEnd: MIDP repaints small rectangles, so a typical update is a fraction
     * of the screen and sending all of it would cost the bus a hundred times more.
     */
    frames++;
    {
        int64_t waited;
        size_t  rows = (size_t) (yEnd - yStart + 1);
        size_t  n    = rows * (size_t) width;
        int64_t t0;

        /*
         * The previous frame's transfer, if it has not finished. THIS is what the VM now
         * pays for the panel -- not the transfer itself, which ran while the VM worked.
         * Reported through vkvm_lcd_stats() as before, so the percentage keeps meaning
         * "time the interpreter did not get" rather than quietly becoming something else.
         */
        waited = reap();

        if (stage_n == 0) {
            /* No staging memory. Correct and slow beats fast and wrong. */
            t0 = esp_timer_get_time();
            set_window(origin_x, origin_y + yStart, width, rows);
            for (y = yStart; y <= yEnd; y++) {
                blit_sync(pixels + (size_t) y * width, (size_t) width);
            }
            busy_us += (unsigned long long) (esp_timer_get_time() - t0) + waited;
        } else {
            /*
             * One chunk at a time: fill a buffer, queue it, move to the other.
             *
             * The whole frame used to be byte-swapped up front into one big buffer and
             * then queued as five transactions. Filling per chunk is the same total work
             * and starts the first transfer sooner, and -- the reason it changed -- it
             * means only a chunk is ever staged, so the staging can live in internal DMA
             * memory, so spi_master never makes a temporary copy of anything.
             */
            size_t per = TX_MAX_BYTES / ((size_t) width * 2);
            size_t r;

            t0 = esp_timer_get_time();
            if (per == 0) {
                per = 1;
            }
            set_window(origin_x, origin_y + yStart, width, rows);
            gpio_set_level(VKVM_PIN_LCD_DC, 1);

            for (r = 0; r < rows; r += per) {
                size_t take = (rows - r < per) ? (rows - r) : per;
                size_t px   = take * (size_t) width;
                int    slot = (int) ((r / per) % (size_t) stage_n);
                uint16_t *buf = stages[slot];
                size_t i;

                /*
                 * Reclaim this buffer before refilling it. With two buffers that means
                 * waiting for the transfer two chunks back, which by then has finished.
                 */
                if (tx_queued >= stage_n) {
                    spi_transaction_t *done;

                    if (spi_device_get_trans_result(dev, &done, portMAX_DELAY) == ESP_OK) {
                        tx_queued--;
                        tx_reaped++;
                    }
                }
                for (i = 0; i < px; i++) {
                    uint16_t p = pixels[((size_t) yStart + r) * width + i];
                    buf[i] = (uint16_t) ((p >> 8) | (p << 8));
                }
                memset(&txs[slot], 0, sizeof(txs[0]));
                txs[slot].length    = px * 16;
                txs[slot].tx_buffer = buf;
                {
                    esp_err_t qerr = spi_device_queue_trans(dev, &txs[slot],
                                                            portMAX_DELAY);
                    if (qerr != ESP_OK) {
                        /*
                         * Finish the frame the slow way rather than leave it part drawn.
                         * Breaking out used to mean the rows below simply never arrived,
                         * which looked like a smaller panel and said nothing about itself.
                         */
                        size_t yy;

                        tx_fail++;
                        tx_last_err = qerr;
                        if (tx_fail_at < 0) {
                            tx_fail_at = (int) (r / per);
                        }
                        reap();
                        set_window(origin_x, origin_y + yStart + (int) r,
                                   width, (int) (rows - r));
                        for (yy = r; yy < rows; yy++) {
                            blit_sync(pixels + (size_t) (yStart + (int) yy) * width,
                                      (size_t) width);
                        }
                        break;
                    }
                }
                tx_queued++;
                tx_total++;
            }
            /* The copy and the window command are the VM's cost; the transfer is not. */
            busy_us += (unsigned long long) (esp_timer_get_time() - t0) + waited;
        }
        sent += (unsigned long long) n * 2;
    }
}

/*
 * A grid that says how much of the panel is actually reachable.
 *
 * WHY IT EXISTS
 *
 * "Only the top 240 rows have anything on them" has two completely different causes and
 * they look identical: either the transfer is not delivering the lower rows, or what is
 * being drawn is smaller than the panel. Reasoning cannot separate them -- the chunking
 * arithmetic was read twice and is correct -- and neither can a photograph of an
 * application list.
 *
 * So: draw the WHOLE PANEL, through the same path a frame takes, with landmarks that can
 * be checked by eye and counted in a photograph.
 *
 *   a 2px border on all four edges     if the bottom edge is missing, the transfer is short
 *   a line every 40px, both axes       tells you WHERE it stops, not just that it does
 *   a number on every line             so a photograph can be read without counting
 *   the last row, labelled in red      "BOTTOM row 319" only appears if row 319 arrived
 *   the corners, marked                the four extremes, so nothing is guessed
 *
 * VKVM_PANEL_TEST_MS=0 holds it forever and never starts the VM. That is the mode for
 * looking at the panel itself: nothing else is running, nothing else has drawn, and the
 * picture on the glass came from exactly one full-frame write.
 */
#ifdef VKVM_PANEL_TEST

#ifndef VKVM_PANEL_TEST_MS
#define VKVM_PANEL_TEST_MS 4000
#endif

#define GRID_STEP 40

static void panel_test_pattern(void) {
    uint16_t *fb;
    int x, y;

    fb = heap_caps_malloc((size_t) PANEL_WIDTH * PANEL_HEIGHT * 2, MALLOC_CAP_SPIRAM);
    if (fb == NULL) {
        fb = heap_caps_malloc((size_t) PANEL_WIDTH * PANEL_HEIGHT * 2, MALLOC_CAP_8BIT);
    }
    if (fb == NULL) {
        printf("[vkvm] panel: no memory for the test grid\n");
        return;
    }

    for (y = 0; y < PANEL_HEIGHT; y++) {
        for (x = 0; x < PANEL_WIDTH; x++) {
            uint16_t c = 0x0000;

            if (x % GRID_STEP == 0 || y % GRID_STEP == 0) {
                c = 0x2104;                     /* the grid itself, dim */
            }
            /* Every other line brighter, so a photograph can be counted in 80s. */
            if ((x % (GRID_STEP * 2) == 0) || (y % (GRID_STEP * 2) == 0)) {
                c = 0x528A;
            }
            /* Border last: it wins over everything. */
            if (x < 2 || x >= PANEL_WIDTH - 2 || y < 2 || y >= PANEL_HEIGHT - 2) {
                c = 0xFFFF;
            }
            fb[y * PANEL_WIDTH + x] = c;
        }
    }

    /* The four corners, so the extremes are marked rather than inferred. */
    for (y = 0; y < 10; y++) {
        for (x = 0; x < 10; x++) {
            fb[y * PANEL_WIDTH + x]                                     = 0x07E0;
            fb[y * PANEL_WIDTH + (PANEL_WIDTH - 1 - x)]                 = 0x07E0;
            fb[(PANEL_HEIGHT - 1 - y) * PANEL_WIDTH + x]                = 0xF800;
            fb[(PANEL_HEIGHT - 1 - y) * PANEL_WIDTH + (PANEL_WIDTH - 1 - x)] = 0xF800;
        }
    }

    {
        char label[40];

        snprintf(label, sizeof(label), "TOP %dx%d", PANEL_WIDTH, PANEL_HEIGHT);
        vkvm_font_draw_ascii(fb, PANEL_WIDTH, PANEL_HEIGHT, 14, 14, 0xFFE0, label);

        for (y = GRID_STEP; y < PANEL_HEIGHT - 24; y += GRID_STEP) {
            snprintf(label, sizeof(label), "%d", y);
            vkvm_font_draw_ascii(fb, PANEL_WIDTH, PANEL_HEIGHT, 4, y + 2, 0xFFFF, label);
        }
        for (x = GRID_STEP; x < PANEL_WIDTH - 24; x += GRID_STEP) {
            snprintf(label, sizeof(label), "%d", x);
            vkvm_font_draw_ascii(fb, PANEL_WIDTH, PANEL_HEIGHT, x + 2, PANEL_HEIGHT / 2,
                                 0xFFFF, label);
        }

        snprintf(label, sizeof(label), "BOTTOM row %d", PANEL_HEIGHT - 1);
        vkvm_font_draw_ascii(fb, PANEL_WIDTH, PANEL_HEIGHT, 14, PANEL_HEIGHT - 24,
                             0xF800, label);
    }

    printf("[vkvm] panel: TEST GRID %dx%d, lines every %d px. The bottom label reads "
           "\"BOTTOM row %d\" and the lower corners are red. If you cannot see them, the "
           "panel is not receiving the last rows.\n",
           PANEL_WIDTH, PANEL_HEIGHT, GRID_STEP, PANEL_HEIGHT - 1);

    vkvm_lcd_present(fb, PANEL_WIDTH, PANEL_HEIGHT, 0, PANEL_HEIGHT - 1, NULL);

    if (VKVM_PANEL_TEST_MS == 0) {
        /*
         * Hold, and never hand the panel to anything else.
         *
         * The point of this mode is that ONE full-frame write is the only thing that has
         * touched the glass, so whatever is on it is the panel's answer and not a
         * composition of several things.
         */
        printf("[vkvm] panel: holding the grid; the VM will not start "
               "(VKVM_PANEL_TEST_MS=0)\n");
        for (;;) {
            vTaskDelay(pdMS_TO_TICKS(1000));
        }
    }
    vTaskDelay(pdMS_TO_TICKS(VKVM_PANEL_TEST_MS));
    reap();
    heap_caps_free(fb);
}
#endif

unsigned long vkvm_lcd_frames(void) {
    return frames;
}

/*
 * WHAT busy_us MEANS NOW.
 *
 * It used to be "time inside the transfer", which was the same thing as "time the VM did
 * not get" because the transfer blocked. It no longer blocks, so those two parted company
 * and the one worth reporting is the second: the wait for the previous frame's transfer,
 * plus the byte-swapping copy and the window command.
 *
 * Keeping the name and changing the meaning would have made the percentage look like it
 * fell for a reason it did not. It did fall, and this is the number that says by how much.
 */
const char *vkvm_lcd_tx_error(int *chunk_index) {
    if (chunk_index != NULL) { *chunk_index = tx_fail_at; }
    return esp_err_to_name(tx_last_err);
}

void vkvm_lcd_tx_stats(unsigned long *queued, unsigned long *failed,
                       unsigned long *reaped, unsigned long *shortfalls) {
    if (queued     != NULL) { *queued     = tx_total; }
    if (failed     != NULL) { *failed     = tx_fail; }
    if (reaped     != NULL) { *reaped     = tx_reaped; }
    if (shortfalls != NULL) { *shortfalls = tx_short; }
}

void vkvm_lcd_stats(unsigned long long *out_us, unsigned long long *out_bytes) {
    if (out_us    != NULL) { *out_us    = busy_us; }
    if (out_bytes != NULL) { *out_bytes = sent; }
}
