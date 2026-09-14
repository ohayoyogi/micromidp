/*
 * Does this board have enough memory to run the VM?
 *
 * Written because the question was being answered from datasheets and the answer kept
 * depending on which document. It measures four things on the board itself and says what
 * they mean, so that "ESP32 has 520KB" and "the VM needs 288KB" stop being compared
 * directly -- they are not the same kind of number.
 *
 * THE NUMBER THAT DECIDES IT IS THE LARGEST CONTIGUOUS BLOCK, NOT THE TOTAL.
 *
 * CLDC HI asks for its whole pool in a single allocation. Free memory scattered across
 * two heaps cannot satisfy it however large the sum is, and on an ESP32 the data-usable
 * SRAM is split into a 200KB DRAM heap and a 128KB D/IRAM heap that the allocator does
 * not merge, because their capability descriptors differ.
 *
 * Nothing here depends on phoneME. Flash it, read one screen of serial output, done.
 */

#include <stdio.h>
#include "esp_chip_info.h"
#include "esp_flash.h"
#include "esp_heap_caps.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

/* The measured floors, from running sixteen MIDlets against a shrinking heap. MIDP needs
 * the Java heap plus about 32KB, and that total is one allocation. */
#define POOL_SMALLEST_MIDLET (224 * 1024)
#define POOL_STARRAID        (288 * 1024)

static void line(const char *what, size_t bytes) {
    printf("  %-34s %8u B  (%4u KB)\n", what, (unsigned) bytes, (unsigned) (bytes / 1024));
}

void app_main(void) {
    esp_chip_info_t info;
    uint32_t        flash = 0;
    size_t          internal_free, internal_big, spiram_free, spiram_big;

    /* USB/UART enumeration eats the first lines otherwise. */
    vTaskDelay(pdMS_TO_TICKS(1500));

    esp_chip_info(&info);
    esp_flash_get_size(NULL, &flash);

    internal_free = heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    internal_big  = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    spiram_free   = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
    spiram_big    = heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM);

    printf("\n=== micromidp memory probe ===\n");
    printf("  chip                               %s, %d core(s), rev %d\n",
           info.model == CHIP_ESP32   ? "ESP32"    :
           info.model == CHIP_ESP32S2 ? "ESP32-S2" :
           info.model == CHIP_ESP32S3 ? "ESP32-S3" : "other",
           info.cores, info.revision);
    line("flash", flash);
    printf("\n  -- internal SRAM --\n");
    line("free (8-bit capable)", internal_free);
    line("largest single block", internal_big);
    printf("\n  -- PSRAM --\n");
    if (spiram_free == 0) {
        printf("  %-34s %s\n", "none", "(WROOM-class module, or CONFIG_SPIRAM off)");
    } else {
        line("free", spiram_free);
        line("largest single block", spiram_big);
    }

    /*
     * The verdict, against the largest block rather than the total, and against PSRAM
     * first because that is where the pool goes when there is any.
     */
    {
        size_t best = spiram_big > internal_big ? spiram_big : internal_big;
        const char *where = spiram_big > internal_big ? "PSRAM" : "internal SRAM";

        printf("\n  -- can the VM's pool be allocated? --\n");
        printf("  best single block: %u KB, in %s\n", (unsigned) (best / 1024), where);
        printf("  %-28s needs %4u KB  ->  %s\n", "smallest MIDlets",
               (unsigned) (POOL_SMALLEST_MIDLET / 1024),
               best >= POOL_SMALLEST_MIDLET ? "FITS" : "does NOT fit");
        printf("  %-28s needs %4u KB  ->  %s\n", "StarRaid",
               (unsigned) (POOL_STARRAID / 1024),
               best >= POOL_STARRAID ? "FITS" : "does NOT fit");
        printf("\n  (a frame buffer is needed on top: 32 KB at 128x128, 77 KB at 176x220)\n");
    }
    printf("=== end ===\n");
}
