# Spotpear RP2350B-MINI-A (RP2350B). NOT VERIFIED -- see boards/rp2350b-mini-a.h.
#
# 16MB, REPORTED BY THE OWNER OF THE BOARD, NOT BY THE VENDOR'S PAGE
#
# The wiki gives the PSRAM option (8MB or none) and never states the flash; the schematic
# shows a generic 8-pin QSPI part with no capacity marking. This number came from the
# person holding one. If yours is a different SKU, pass -DVKVM_FLASH_KB=<KB> -- a value
# given on the command line already exists as a cache entry and wins over the default here.
#
# Check it with the board in BOOTSEL:
#
#     picotool info -a
#
# Getting this wrong is not symmetric. Too low wastes filesystem; TOO HIGH WRAPS: flash
# addresses fold at the real size, so the filesystem's writes land on top of the program,
# and nothing reports it.
#
# 16MB IS WHAT MAKES THE APPLICATION MANAGER POSSIBLE HERE
#
# On the 2MB board the program leaves about 24KB before the filesystem starts, which is
# most of why no RP2350 has run MIDP's own manager. With 16MB the filesystem is 14MB and
# that constraint is gone, so VKVM_BOOT_MODE=ams is buildable on this board -- the first
# RP2350 for which it is. The other half of why was soft keys, and this board has two.
#
# PICO_BOARD=none, NOT pico2, AND THE DIFFERENCE IS 18 PINS
#
# pico2.h sets PICO_RP2350A 1, which is the 30-pin RP2350A -- the wrong die for this
# board. That define is not cosmetic: platform_defs.h switches NUM_BANK0_GPIOS between 30
# and 48 on it, and ADC_BASE_PIN between 26 and 40.
#
# The current pin map below tops out at GP29, so pico2 would build and run today and fail
# the moment anything is put on P2, which is exactly where the board header promises to put
# audio and an SD card. none.h is empty, and pico/platform.h defaults PICO_RP2350A to 0 --
# the B -- when no board header sets it, which is what this board is.
#
# What none.h costs is PICO_FLASH_SIZE_BYTES, set below, and the default UART pins, which
# this build does not use (pico_enable_stdio_uart is 0; the log goes over USB).
set(PICO_BOARD none)
if(NOT VKVM_FLASH_KB)
    set(VKVM_FLASH_KB 16384)
endif()
# The SDK's own notion of the same number, which none.h does not supply. Kept in step with
# VKVM_FLASH_KB rather than written twice: two flash sizes that disagree is a bug that
# reports itself only as corruption.
math(EXPR PICO_FLASH_SIZE_BYTES "${VKVM_FLASH_KB} * 1024")
if(NOT VKVM_PANEL)
    set(VKVM_PANEL ILI9341)
endif()

# Room for JSR-135, which is what makes sound possible at all.
#
# The program has to fit below this and the filesystem starts here. 1,344 KB was the figure
# every board used until the audio stack arrived; MMAPI adds 165 KB and does not fit in the
# 20 KB that was spare. 192 KB comes out of the filesystem instead, which on this board
# means 16 MB losing 192 KB, which is not a number anyone will notice.
#
# A board built WITHOUT sound does not need the extra and loses nothing measurable by having
# it -- so this is not conditional on the audio flags. One number per board is worth more
# than a number that depends on how the phoneME underneath it was built.
if(NOT VKVM_FS_OFFSET_KB)
    set(VKVM_FS_OFFSET_KB 1536)
endif()
