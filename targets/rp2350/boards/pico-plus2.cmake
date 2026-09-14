# Pimoroni Pico Plus 2 (RP2350B). NOT VERIFIED -- see boards/pico-plus2.h.
#
# 48 GPIO and 16MB flash answer the verified board's two shortages. The 8MB of PSRAM
# does not become usable by naming the board: the SDK knows its chip select and ships no
# code to bring it up. See VKVM_HAS_PSRAM in the header.
#
# PICO_BOARD is the SDK's own board notion; the VKVM_* are this project's. Each is a
# default: a value given on the command line already exists as a cache entry and wins.
#
set(PICO_BOARD pimoroni_pico_plus2_rp2350)
if(NOT VKVM_FLASH_KB)
    set(VKVM_FLASH_KB 16384)
endif()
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
