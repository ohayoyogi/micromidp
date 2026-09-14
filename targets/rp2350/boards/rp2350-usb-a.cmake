# Waveshare RP2350-USB-A. The board this tree was verified on.
#
# 2MB flash. Wrong values here do not fail -- flash addresses wrap at the real size, so a
# too-large number writes on top of the program.
#
# PICO_BOARD is the SDK's own board notion; the VKVM_* are this project's. Each is a
# default: a value given on the command line already exists as a cache entry and wins.
#
set(PICO_BOARD pico2)
if(NOT VKVM_FLASH_KB)
    set(VKVM_FLASH_KB 2048)
endif()
if(NOT VKVM_PANEL)
    set(VKVM_PANEL ILI9341)
endif()
