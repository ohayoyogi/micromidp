#
# Raspberry Pi Pico 2. The reference RP2350A board.
#
# PICO_BOARD=pico2 is correct here and is NOT correct for every board in this directory:
# it sets PICO_RP2350A, which caps the SDK at 30 GPIO. That is right for an RP2350A and
# wrong for the RP2350B on the MINI-A, which uses "none" and asserts the pin count itself.
#
set(PICO_BOARD pico2)

# 4MB, twice the verified Waveshare board. The extra goes to the filesystem, which is what
# decides whether the application manager's suite store fits.
if(NOT VKVM_FLASH_KB)
    set(VKVM_FLASH_KB 4096)
endif()

if(NOT VKVM_PANEL)
    set(VKVM_PANEL ILI9341)
endif()

# Room for JSR-135, which is what makes sound possible at all.
#
# The program has to fit below this and the filesystem starts here. 1,344 KB was the figure
# every board used until the audio stack arrived; MMAPI adds 165 KB and does not fit in the
# 20 KB that was spare. 192 KB comes out of the filesystem instead, which on this board
# means 4,096 KB of flash losing 192 of about 2,700 that were never used.
#
# A board built WITHOUT sound does not need the extra and loses nothing measurable by having
# it -- so this is not conditional on the audio flags. One number per board is worth more
# than a number that depends on how the phoneME underneath it was built.
#
# VKVM_SYNTH=mss is 300 KB larger (the drum samples alone are 234 KB), so it asks for 1,856 KB.
# The filesystem loses the difference and still has about 2.2 MB. The build checks the
# program against this number after linking.
if(NOT VKVM_FS_OFFSET_KB)
    if(VKVM_SYNTH STREQUAL "mss")
        set(VKVM_FS_OFFSET_KB 1856)
    else()
        set(VKVM_FS_OFFSET_KB 1536)
    endif()
endif()

#
# 62.5 MHz on the panel, which is what makes 176x220 playable here.
#
# MEASURED ON HARDWARE (2026-09-14): PlanetJump at 176x220 with sound runs at 24.2 fps with
# the panel taking 44% of wall time. At 32 MHz the same frame costs 27ms instead of 13.5,
# and the difference is time the interpreter does not get -- on this board the staging
# buffer cannot hold a whole 176x220 frame once audio has taken its 44KB, so every
# full-screen repaint is a wait rather than an overlap.
#
# It is set HERE rather than in panel.c because 32 MHz is what the other boards were
# verified at, and a clock that has only been tried on one module is not a global default.
#
# IF THE PICTURE TEARS, SHEARS OR SHOWS CONFETTI while the geometry stays correct, this is
# the cause and not the wiring: pass -DVKVM_PANEL_BAUD=32000000. An ILI9341's datasheet asks
# for about 15 MHz; the modules sold for hobby use almost all run far above it, which is why
# this is measured rather than computed.
#
if(NOT VKVM_PANEL_BAUD)
    set(VKVM_PANEL_BAUD 62500000)
endif()
