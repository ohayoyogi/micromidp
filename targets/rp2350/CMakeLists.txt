cmake_minimum_required(VERSION 3.13)

#
# Which board. Chosen before the SDK is imported, because a board file sets PICO_BOARD --
# the SDK's own notion -- along with this project's flash size and panel defaults.
#
# A board is not a target. "RP2350" names a chip; it does not say how many pins reach the
# outside, how much flash there is, or whether the status light is a WS2812. See
# boards/README.md and include/vkvm_pins.h.
#
set(VKVM_BOARD "rp2350-usb-a" CACHE STRING "Board: see boards/")
if(NOT EXISTS "${CMAKE_CURRENT_LIST_DIR}/boards/${VKVM_BOARD}.cmake")
    file(GLOB _vkvm_boards RELATIVE "${CMAKE_CURRENT_LIST_DIR}/boards"
         "${CMAKE_CURRENT_LIST_DIR}/boards/*.cmake")
    string(REPLACE ".cmake" "" _vkvm_boards "${_vkvm_boards}")
    message(FATAL_ERROR
        "unknown board '${VKVM_BOARD}'. Available: ${_vkvm_boards}")
endif()
include("${CMAKE_CURRENT_LIST_DIR}/boards/${VKVM_BOARD}.cmake")
message(STATUS "micromidp: board ${VKVM_BOARD} (flash ${VKVM_FLASH_KB} KB, panel ${VKVM_PANEL})")

#
# WHERE THE PROGRAM HAS TO END, WHICH IS WHERE THE FILESYSTEM BEGINS.
#
# It was 0x150000 -- 1,344 KB -- written into lfs_flash.c and again into
# scripts/make-rp2350-image.sh, and it is the real constraint on this target rather than the
# size of the flash. The program had about 20 KB to spare against it.
#
# THEN JSR-135 ARRIVED AND COSTS 165 KB (measured on the ESP32-S3; see docs/AUDIO.md).
# There is no arrangement of that in 20 KB, so the boundary has to move, and moving it takes
# the space out of the filesystem: a board gets sound at the cost of room for jars.
#
# It is per board because the answer is: 2 MB cannot afford it and 4 MB barely notices.
# There is no default here on purpose -- the board file decides, and the value it decides is
# the same number the image script must use, so it is written into vkvm-image.env below
# rather than passed to two places by hand.
#
if(NOT VKVM_FS_OFFSET_KB)
    set(VKVM_FS_OFFSET_KB 1344)     # 0x150000, what every board had before this was an option
endif()
math(EXPR VKVM_FS_OFFSET "${VKVM_FS_OFFSET_KB} * 1024")
message(STATUS "micromidp: program ceiling ${VKVM_FS_OFFSET_KB} KB")

set(PICO_PLATFORM rp2350-arm-s)
include($ENV{PICO_SDK_PATH}/external/pico_sdk_import.cmake)

project(micromidp_rp2350 C CXX ASM)
pico_sdk_init()

add_executable(micromidp
    src/main.c
    src/lfs_flash.c
    src/led.c
    src/panel.c
    src/psram.c
    src/i2c.c
    src/pinwalk.c
    src/keys.c
    src/audio.c
    ${CMAKE_CURRENT_LIST_DIR}/../common/vkvm_ams.c
    ${CMAKE_CURRENT_LIST_DIR}/../common/keys_gpio.c
    ${CMAKE_CURRENT_LIST_DIR}/../common/vkvm_core1.c
    ${CMAKE_CURRENT_LIST_DIR}/../common/audio_tone.c
    ${CMAKE_CURRENT_LIST_DIR}/../common/audio_synth.c
    ${CMAKE_CURRENT_LIST_DIR}/../../vendor/littlefs/lfs.c
    ${CMAKE_CURRENT_LIST_DIR}/../../vendor/littlefs/lfs_util.c)

# littlefs assumes a hosted libc for its assertions and tracing; neither is wanted in a
# build whose only output channel is one serial line.
target_compile_definitions(micromidp PRIVATE LFS_NO_ASSERT LFS_NO_DEBUG LFS_NO_WARN
                                               LFS_NO_ERROR LFS_NO_MALLOC)

#
# The size of the flash on the board this is for. The one number that has to be right:
# flash addresses wrap at the real size, so getting it wrong does not fail, it writes
# somewhere else. 2048 for the module measured here, 4096 for a Pico 2, 16384 for a
# Pico Plus 2.
#
#
# The stack. The SDK's default is 2 KB and the CLDC interpreter recurses through it: every
# Java call is a C call here, because this build uses the C interpreter. The ESP32-S3 port
# needed 32 KB for the same reason; this one was left at the default and the VM started,
# ran, and then failed to install a suite -- which is what a stack that has quietly grown
# into whatever is below it looks like, since the SDK does not fit a guard page by default.
#
target_compile_definitions(micromidp PRIVATE PICO_STACK_SIZE=0x8000)

#
# AND MAKE OVERFLOWING IT LOUD, ON BOTH CORES.
#
# How deep this stack goes is a property of the MIDLET, not of the port: the C interpreter
# turns every Java call into a C call, so C depth follows Java depth. A measurement from one
# MIDlet is a floor, never a ceiling, and there is no number that is safe for content nobody
# has run yet.
#
# What can be fixed is the failure. Today an overflow is silent -- the stack grows down into
# the C heap, which is where the VM's pool, the frame buffer and the panel's staging buffer
# live, so the damage appears later, somewhere else, as something else. That is precisely
# how core 1 died on this branch, and it took two hardware round trips to find.
#
# PICO_USE_STACK_GUARDS costs no RAM and no MPU region on this chip: on RP2350-ARM the SDK
# sets MSPLIM, the Armv8-M stack limit register, and the hardware refuses the push. It is
# installed per core, so core 1 gets one at the base of the stack vkvm_core1.c hands to
# multicore_launch_core1_with_stack.
#
# A violation locks core 0 up rather than printing -- exception entry cannot stack either --
# but that is no longer silent HERE, because core 1 is still running and its watchdog says
# "THE VM HAS NOT RUN FOR n ms" with the last breadcrumb. Two diagnostics that were built
# separately turn out to cover each other.
#
target_compile_definitions(micromidp PRIVATE PICO_USE_STACK_GUARDS=1)
if(VKVM_JAPANESE_FONT_PROFILE)
    if(NOT VKVM_JAPANESE_FONT_PROFILE STREQUAL "compact" AND
       NOT VKVM_JAPANESE_FONT_PROFILE STREQUAL "standard" AND
       NOT VKVM_JAPANESE_FONT_PROFILE STREQUAL "roomy")
        message(FATAL_ERROR "VKVM_JAPANESE_FONT_PROFILE must be compact, standard, roomy, or empty")
    endif()
    target_compile_definitions(micromidp PRIVATE
        VKVM_JAPANESE_FONT_PROFILE="${VKVM_JAPANESE_FONT_PROFILE}")
endif()

# The WS2812's timing is generated by PIO rather than by the processor: the protocol
# encodes a bit in the width of a pulse, so a late edge is a different bit, and bit-banging
# it means disabling interrupts for the whole word -- on a board whose job is to keep
# handing timeslices to a VM.
pico_generate_pio_header(micromidp ${CMAKE_CURRENT_LIST_DIR}/src/ws2812.pio)

# I2S, for the same reason and more so: this chip has no I2S peripheral at all, so the bit
# clock, the word select and the data all come out of a state machine. See src/i2s.pio.
pico_generate_pio_header(micromidp ${CMAKE_CURRENT_LIST_DIR}/src/i2s.pio)

#
# CORE 1'S STACK, WHICH IS NOT THE VM'S.
#
# PICO_CORE1_STACK_SIZE defaults to PICO_STACK_SIZE, and this target sets that to 32KB
# because the C interpreter turns every Java call into a C call. Nothing of the sort runs on
# core 1: the jobs there are a heartbeat, a key scan and an audio refill, the deepest of
# which puts one block of samples on the stack. Leaving it at the default would spend 32KB
# of a 520KB chip on nothing, and on this board the framebuffer is already competing for it.
#
target_compile_definitions(micromidp PRIVATE PICO_CORE1_STACK_SIZE=0x1000)

#
# LET malloc RETURN NULL. THIS FIRMWARE MEANS IT.
#
# PICO_MALLOC_PANIC defaults to 1, and the SDK's check_alloc() then calls panic("Out of
# memory") the moment an allocation fails -- or merely reaches __StackLimit. That is a
# reasonable default for a program with no plan for failure, and this one has two:
#
#   panel.c      asks for a whole frame of staging on the first frame and RUNS
#                SYNCHRONOUSLY IF IT CANNOT HAVE IT. Its own comment predicts this exact
#                board: "a Pico 2 at 176x220 has about 42KB free and needs 77KB ... the two
#                behaviours are chosen by malloc rather than by a build flag".
#   memory.c     halves the VM heap until it fits, and reports the refusal otherwise.
#
# Both were dead code. The panic fired first, so a board that should have printed "no room
# for a 77 KB staging buffer; transfers block the VM" and carried on instead died at its
# first frame with "*** PANIC *** Out of memory" -- no size, no file, and not even a hint
# that the failed allocation was optional.
#
# What is given up is the panic on an unchecked NULL. That is worth less than it sounds
# here: the two allocations big enough to fail are both checked, and the end-of-boot report
# in main.c prints what is actually left, which the panic never did.
#
target_compile_definitions(micromidp PRIVATE PICO_MALLOC_PANIC=0)

#
# Sound. Three knobs, all of which have a working default; see src/audio.c.
#
#
# WHETHER THIS FIRMWARE HAS SOUND, DECIDED HERE AND NOWHERE ELSE.
#
# The board header carries the default and CMake resolves it, so exactly one value reaches
# the compiler. It matters because the answer has to be compared against the phoneME
# libraries below: sound needs JSR-135 in libjvm.a, and the two disagreeing is not a
# wasteful build, it is one that does not fit -- a no-audio firmware against a JSR-135
# library is 11KB short of a 288KB pool.
#
set(VKVM_AUDIO "" CACHE STRING "Sound: ON or OFF. Empty = the board file's default")
if(VKVM_AUDIO STREQUAL "")
    # Read the board's own default rather than duplicating it here. The soft-key check
    # below reads the same file the same way.
    file(READ "${CMAKE_CURRENT_LIST_DIR}/boards/${VKVM_BOARD}.h" _vkvm_board_audio)
    if(_vkvm_board_audio MATCHES "#define[ 	]+VKVM_HAS_AUDIO[ 	]+1")
        set(_vkvm_audio 1)
    else()
        set(_vkvm_audio 0)
    endif()
elseif(VKVM_AUDIO)
    set(_vkvm_audio 1)
else()
    set(_vkvm_audio 0)
endif()
target_compile_definitions(micromidp PRIVATE VKVM_HAS_AUDIO=${_vkvm_audio})
message(STATUS "micromidp: audio ${_vkvm_audio}")

set(VKVM_AUDIO_LEVEL_PERCENT "" CACHE STRING "Output level in percent of full scale (100 = unity, 50 = -6 dB). Empty = unity")
if(VKVM_AUDIO_LEVEL_PERCENT)
    target_compile_definitions(micromidp PRIVATE VKVM_AUDIO_LEVEL_PERCENT=${VKVM_AUDIO_LEVEL_PERCENT})
endif()

set(VKVM_AUDIO_TONE_HZ "" CACHE STRING
    "Play this tone for ever instead of MIDlet audio. For testing an amplifier")
if(VKVM_AUDIO_TONE_HZ)
    target_compile_definitions(micromidp PRIVATE VKVM_AUDIO_TONE_HZ=${VKVM_AUDIO_TONE_HZ})
    message(STATUS "micromidp: TONE BUILD -- ${VKVM_AUDIO_TONE_HZ} Hz, MIDlet audio off")
endif()
set(VKVM_I2S_SLOT_BITS "" CACHE STRING "I2S slot width, 16 or 32 (default 32)")
if(VKVM_I2S_SLOT_BITS)
    target_compile_definitions(micromidp PRIVATE VKVM_I2S_SLOT_BITS=${VKVM_I2S_SLOT_BITS})
endif()
set(VKVM_I2S_BLOCK_FRAMES "" CACHE STRING "Frames per DMA block (default 256)")
if(VKVM_I2S_BLOCK_FRAMES)
    target_compile_definitions(micromidp PRIVATE
        VKVM_I2S_BLOCK_FRAMES=${VKVM_I2S_BLOCK_FRAMES})
endif()

#
# Which display controller is wired up. They share the commands this driver uses at run
# time and differ only in how they are woken and in two defaults; see src/panel.c.
#
target_compile_definitions(micromidp PRIVATE
    VKVM_BOARD_HEADER="${CMAKE_CURRENT_LIST_DIR}/boards/${VKVM_BOARD}.h")

#
# Panel knobs, the same set the ESP32-S3 target has.
#
# THESE DESCRIBE THE PANEL, NOT THE BOARD, so they exist on both targets on purpose --
# the module list in docs/SETUP.md is shared, and a fault that belongs to a controller
# will turn up wherever that controller is plugged in. See docs/SETUP.md.
#
#
# The panel's SPI clock, which is the frame rate ceiling and costs no RAM.
#
# 32 MHz is the default and was chosen before anything correct had been on the glass; the
# comment in panel.c says to raise it once something had. Something has. The ceiling is
# clk_peri/2, which is 75 MHz here.
#
# IT MATTERS MOST WHERE THE STAGING BUFFER DOES NOT FIT. With staging, the transfer overlaps
# the VM and the clock only sets the frame rate; without it -- 176x220 on a Pico 2 with
# audio -- the VM waits for the wire, so this clock is time the interpreter does not get.
# 27ms a frame at 32 MHz, and arithmetic says half that at 62.5.
#
# An ILI9341's datasheet asks for about 15 MHz and the modules sold for hobby use almost all
# run far above it, because the limit is conservative for a write-only stream. If the
# picture tears or shows confetti while the geometry stays right, this is the knob.
#
#
# NOT `set(... CACHE ...)`, AND THAT IS THE WHOLE POINT.
#
# The board file supplies the default, the way VKVM_PANEL and VKVM_FLASH_KB do. Declaring a
# cache entry for it here as well DELETED that default: CMake removes the normal variable of
# a name when a cache entry for it is first created, so pico2.cmake's 62500000 vanished and
# the build silently fell back to 32 MHz. It was caught by the panel printing the clock it
# actually got -- "first frame 27168 us ... at 32 MHz" on a board configured for 62.5.
#
# -D on the command line still wins, because that populates the cache before the board file
# is read and its `if(NOT VKVM_PANEL_BAUD)` then leaves it alone.
#
if(VKVM_PANEL_BAUD)
    target_compile_definitions(micromidp PRIVATE PANEL_BAUD=${VKVM_PANEL_BAUD})
    message(STATUS "micromidp: panel SPI ${VKVM_PANEL_BAUD} Hz")
endif()

#
# 180 degrees, for a module whose glass is mounted the other way round.
#
# It is a property of the MODULE -- two panels with the same controller can disagree -- so
# it belongs on the command line beside VKVM_PANEL rather than in a board file. Done in the
# controller, which costs nothing; see the note in src/panel.c for why not in the transfer.
#
option(VKVM_PANEL_FLIP "Rotate the picture 180 degrees in the controller" OFF)
if(VKVM_PANEL_FLIP)
    target_compile_definitions(micromidp PRIVATE VKVM_PANEL_FLIP=1)
    message(STATUS "micromidp: panel flipped 180 degrees")
endif()

set(VKVM_PANEL_W "" CACHE STRING "Visible panel width (blank = the controller's)")
set(VKVM_PANEL_H "" CACHE STRING "Visible panel height (blank = the controller's)")
set(VKVM_PANEL_COL_OFFSET "" CACHE STRING "Where the glass starts inside the controller, X")
set(VKVM_PANEL_ROW_OFFSET "" CACHE STRING "Where the glass starts inside the controller, Y")
set(VKVM_PANEL_SLPOUT_MS "" CACHE STRING "Settling after SLPOUT, ms (default 120)")
# NOT if(VKVM_PANEL_SLPOUT_MS): CMake reads "0" as false, so asking for no delay at all
# silently got the default instead -- which is exactly the value a bisection
# needs to be able to set.
if(NOT VKVM_PANEL_SLPOUT_MS STREQUAL "")
    target_compile_definitions(micromidp PRIVATE PANEL_SLPOUT_MS=${VKVM_PANEL_SLPOUT_MS})
endif()
set(VKVM_PANEL_SETTLE_MS "" CACHE STRING "Extra settling after DISPON, ms (default 500)")
set(VKVM_PANEL_TRACE_FRAMES "" CACHE STRING "Log this many frames' geometry at startup")
set(VKVM_PANEL_WARMUP_MS "" CACHE STRING "Extra wait after panel init, ms (diagnostic)")
if(VKVM_PANEL_W)
    target_compile_definitions(micromidp PRIVATE PANEL_WIDTH=${VKVM_PANEL_W})
endif()
if(VKVM_PANEL_H)
    target_compile_definitions(micromidp PRIVATE PANEL_HEIGHT=${VKVM_PANEL_H})
endif()
if(VKVM_PANEL_COL_OFFSET)
    target_compile_definitions(micromidp PRIVATE PANEL_COL_OFFSET=${VKVM_PANEL_COL_OFFSET})
endif()
if(VKVM_PANEL_ROW_OFFSET)
    target_compile_definitions(micromidp PRIVATE PANEL_ROW_OFFSET=${VKVM_PANEL_ROW_OFFSET})
endif()
# NOT if(VKVM_PANEL_SETTLE_MS): CMake reads "0" as false, so asking for no delay at all
# silently got the default instead -- which is exactly the value a bisection
# needs to be able to set.
if(NOT VKVM_PANEL_SETTLE_MS STREQUAL "")
    target_compile_definitions(micromidp PRIVATE PANEL_SETTLE_MS=${VKVM_PANEL_SETTLE_MS})
endif()
# NOT if(VKVM_PANEL_TRACE_FRAMES): CMake reads "0" as false, so asking for no delay at all
# silently got the default instead -- which is exactly the value a bisection
# needs to be able to set.
if(NOT VKVM_PANEL_TRACE_FRAMES STREQUAL "")
    target_compile_definitions(micromidp PRIVATE VKVM_PANEL_TRACE_FRAMES=${VKVM_PANEL_TRACE_FRAMES})
endif()
# NOT if(VKVM_PANEL_WARMUP_MS): CMake reads "0" as false, so asking for no delay at all
# silently got the default instead -- which is exactly the value a bisection
# needs to be able to set.
if(NOT VKVM_PANEL_WARMUP_MS STREQUAL "")
    target_compile_definitions(micromidp PRIVATE VKVM_PANEL_WARMUP_MS=${VKVM_PANEL_WARMUP_MS})
endif()

if(VKVM_PANEL STREQUAL "ILI9225")
    target_compile_definitions(micromidp PRIVATE VKVM_PANEL_ILI9225=1)
elseif(VKVM_PANEL STREQUAL "ST7735S")
    target_compile_definitions(micromidp PRIVATE VKVM_PANEL_ST7735S=1)
elseif(VKVM_PANEL STREQUAL "ILI9341")
    target_compile_definitions(micromidp PRIVATE VKVM_PANEL_ILI9341=1)
elseif(VKVM_PANEL STREQUAL "ST7789")
    target_compile_definitions(micromidp PRIVATE VKVM_PANEL_ST7789=1)
else()
    # Rejected rather than defaulted. This used to fall through to ST7789, so a typo built
    # a firmware for the wrong controller and said nothing -- and a panel driven by the
    # wrong one does not fail cleanly, it shows a plausible-looking wrong picture.
    message(FATAL_ERROR
        "VKVM_PANEL must be ILI9341, ST7789, ST7735S or ILI9225, not '${VKVM_PANEL}'")
endif()
message(STATUS "micromidp: panel ${VKVM_PANEL}")

#
# The J2ME canvas. Empty means the target default (176x220), which is sized for this
# board's RAM rather than for any particular panel.
#
# It has to be settable because the panel and the canvas are different choices: an ST7735S
# module is 128x160, and asking MIDP for 176x220 on one draws most of the screen off the
# glass. The ESP32-S3 target has had this option; this is the same one.
#
#
# Overlapped panel transfer. On by default; the driver still falls back on its own when
# there is no room for the staging buffer, so this switch is for the case where the
# hardware misbehaves rather than the case where the memory is short.
#
option(VKVM_PANEL_STAGE "Overlap the panel transfer with the VM" ON)
if(NOT VKVM_PANEL_STAGE)
    target_compile_definitions(micromidp PRIVATE VKVM_PANEL_STAGE=0)
    message(STATUS "micromidp: panel transfer is synchronous (VKVM_PANEL_STAGE=OFF)")
endif()

set(VKVM_SCREEN "" CACHE STRING "J2ME canvas, e.g. 128x160. Empty = the target default")
if(VKVM_SCREEN)
    if(NOT VKVM_SCREEN MATCHES "^([0-9]+)x([0-9]+)$")
        message(FATAL_ERROR "VKVM_SCREEN must look like 128x160, not '${VKVM_SCREEN}'")
    endif()
    target_compile_definitions(micromidp PRIVATE
        SCREEN_W=${CMAKE_MATCH_1} SCREEN_H=${CMAKE_MATCH_2})
    math(EXPR _vkvm_fb "${CMAKE_MATCH_1} * ${CMAKE_MATCH_2} * 2")
    message(STATUS "micromidp: screen ${VKVM_SCREEN} (frame buffer ${_vkvm_fb} bytes)")
endif()

#
# Two ways to boot, chosen at build time -- the same option the ESP32-S3 target has.
#
#   midlet (default)  install and run the first suite. One application, no menu, nothing
#                     between power-on and it.
#   ams               install everything the manifest names, then hand the screen to
#                     MIDP's own application manager.
#
# ams NEEDS SOFT KEYS: the manager's menus live on them.
#
# THIS CHECK IS A COURTESY, NOT THE GUARANTEE. It reads the board file and proves only that
# the board DECLARES soft keys -- and it passed while src/keys.c listed five keys and
# ignored the two it had been given, which certified an image whose select key opened a
# menu nobody could answer. The check that cannot be fooled is the #error in src/keys.c,
# beside the table that has to contain them. This one survives because it gives a better
# message, earlier.
#
set(VKVM_BOOT_MODE "midlet" CACHE STRING "Boot into: midlet or ams")
if(VKVM_BOOT_MODE STREQUAL "ams")
    file(READ "${CMAKE_CURRENT_LIST_DIR}/boards/${VKVM_BOARD}.h" _vkvm_board_src)
    if(NOT _vkvm_board_src MATCHES "VKVM_PIN_KEY_SOFT1")
        message(FATAL_ERROR
            "VKVM_BOOT_MODE=ams needs soft keys, and board '${VKVM_BOARD}' defines none. "
            "MIDP's application manager puts its menus on them; without them it starts "
            "and cannot be navigated.")
    endif()
    target_compile_definitions(micromidp PRIVATE VKVM_BOOT_AMS=1)
elseif(NOT VKVM_BOOT_MODE STREQUAL "midlet")
    message(FATAL_ERROR "VKVM_BOOT_MODE must be 'midlet' or 'ams', not '${VKVM_BOOT_MODE}'")
endif()
message(STATUS "micromidp: boot mode ${VKVM_BOOT_MODE}")

#
# Where the VM's heap comes from.
#
# Off by default: the SRAM heap is what every measurement on this board so far was taken
# with, and the point of the option is to be able to take the same measurement the other
# way. Keep the heap SIZE identical across the two builds when comparing -- otherwise the
# comparison is of two things at once.
#
set(VKVM_HEAP_KB "" CACHE STRING "VM heap in KB. Empty = the board file's value")
set(VKVM_POOL_KB "" CACHE STRING "VM pool in KB. Empty = the board file's value")
if(VKVM_HEAP_KB)
    target_compile_definitions(micromidp PRIVATE VKVM_HEAP_KB=${VKVM_HEAP_KB})
endif()
if(VKVM_POOL_KB)
    target_compile_definitions(micromidp PRIVATE VKVM_POOL_KB=${VKVM_POOL_KB})
endif()

# Pin the PSRAM clock divisor instead of sweeping. Higher divisor, slower part, less
# current -- which matters on a board whose one regulator also feeds the panel.
# A bench instrument: drive each display pin in turn and stop. For finding a pin that no
# longer drives, after something shorted one to ground. Nothing else runs.
option(VKVM_PIN_WALK "Walk the display pins instead of starting the VM" OFF)
if(VKVM_PIN_WALK)
    target_compile_definitions(micromidp PRIVATE VKVM_PIN_WALK=1)
    message(STATUS "micromidp: PIN WALK build -- this does not run the VM")
endif()

# Backlight duty, 0..255. The largest current in the system; see panel.c.
set(VKVM_BL_LEVEL "" CACHE STRING "Backlight PWM level 0-255. Empty = full")
if(VKVM_BL_LEVEL)
    target_compile_definitions(micromidp PRIVATE VKVM_BL_LEVEL=${VKVM_BL_LEVEL})
    message(STATUS "micromidp: backlight ${VKVM_BL_LEVEL}/255")
endif()

set(VKVM_PSRAM_DIV "" CACHE STRING "Force the PSRAM SPI divisor (2, 3 or 4). Empty = sweep")
if(VKVM_PSRAM_DIV)
    target_compile_definitions(micromidp PRIVATE VKVM_PSRAM_DIV=${VKVM_PSRAM_DIV}u)
    message(STATUS "micromidp: PSRAM divisor forced to /${VKVM_PSRAM_DIV}")
endif()

option(VKVM_HEAP_IN_PSRAM "Take the VM's heap from PSRAM instead of SRAM" OFF)
if(VKVM_HEAP_IN_PSRAM)
    target_compile_definitions(micromidp PRIVATE VKVM_HEAP_IN_PSRAM=1)
    message(STATUS "micromidp: VM heap from PSRAM")
endif()

#
# WHICH SOURCE THIS IMAGE CAME FROM.
#
# Not a version: a .uf2 carries no indication of what it was built from, and this project
# has already handed over images whose identity could only be guessed from their size. A
# short revision in the boot log settles "is that the build I think it is" without anybody
# having to remember.
#
# -dirty matters more than the hash. An image built from edited sources is the one nobody
# can reproduce, and it is exactly the kind that gets sent to somebody with hardware.
#
execute_process(COMMAND git -C "${CMAKE_CURRENT_LIST_DIR}" rev-parse --short HEAD
                OUTPUT_VARIABLE _vkvm_rev OUTPUT_STRIP_TRAILING_WHITESPACE
                ERROR_QUIET RESULT_VARIABLE _vkvm_rev_rc)
if(NOT _vkvm_rev_rc EQUAL 0)
    set(_vkvm_rev "unknown")
else()
    execute_process(COMMAND git -C "${CMAKE_CURRENT_LIST_DIR}" status --porcelain
                    OUTPUT_VARIABLE _vkvm_dirty ERROR_QUIET)
    if(NOT _vkvm_dirty STREQUAL "")
        set(_vkvm_rev "${_vkvm_rev}-dirty")
    endif()
endif()
target_compile_definitions(micromidp PRIVATE VKVM_BUILD_REV="${_vkvm_rev}")
message(STATUS "micromidp: source ${_vkvm_rev}")

target_compile_definitions(micromidp PRIVATE VKVM_FLASH_KB=${VKVM_FLASH_KB})
message(STATUS "micromidp: flash ${VKVM_FLASH_KB} KB")

#
# How much of the flash the filesystem occupies.
#
# It used to be everything from 0x150000 to the end, which is right on a 2MB part and
# absurd on a 16MB one: an EMPTY littlefs still occupies every byte it was formatted over,
# and a .uf2 spends 512 bytes per 256 of payload. 14.6MB of empty filesystem became a 33MB
# download to move about 2MB of content.
#
# 4MB is the cap. MIDP's skin is 636KB and jars of the period run 50-200KB, so it is many
# times what anyone installs by hand, and it leaves the rest of a large part unformatted
# and available to a later version that wants it.
#
set(VKVM_FS_KB "" CACHE STRING "Filesystem size in KB. Empty = as much as makes sense")
if(NOT VKVM_FS_KB)
    math(EXPR _vkvm_fs_max "${VKVM_FLASH_KB} - ${VKVM_FS_OFFSET_KB} - 4")
    if(_vkvm_fs_max GREATER 4096)
        set(VKVM_FS_KB 4096)
    else()
        set(VKVM_FS_KB ${_vkvm_fs_max})
    endif()
endif()
target_compile_definitions(micromidp PRIVATE VKVM_FS_KB=${VKVM_FS_KB}
                                             VKVM_FS_OFFSET=${VKVM_FS_OFFSET})
message(STATUS "micromidp: filesystem ${VKVM_FS_KB} KB")

#
# What the image script has to agree with, written where it can read it.
#
# These have to match between the firmware and the filesystem built for it, and until this
# file existed they were passed twice -- once to this build and once to make-rp2350-image.sh
# -- with nothing checking. Every one of the mismatches is quiet. VKVM_BOOT_MODE wrong
# produces a manager with no icons, which arrives as a NullPointerException from an
# unrelated class; the flash size wrong produces a filesystem that mounts and then does not
# match its own block count; and VKVM_FS_OFFSET_KB wrong writes the filesystem at an address
# the firmware does not read from, so an image that built and flashed perfectly comes up
# with nothing installed.
#
# So the build records what it chose and the script reads it. One place decides.
#
file(WRITE "${CMAKE_BINARY_DIR}/vkvm-image.env"
"# Written by targets/rp2350/CMakeLists.txt. Read by scripts/make-rp2350-image.sh.\n"
"# Do not edit: rebuild instead.\n"
"VKVM_BOARD=${VKVM_BOARD}\n"
"VKVM_FLASH_KB=${VKVM_FLASH_KB}\n"
"VKVM_FS_KB=${VKVM_FS_KB}\n"
"VKVM_FS_OFFSET_KB=${VKVM_FS_OFFSET_KB}\n"
"VKVM_BOOT_MODE=${VKVM_BOOT_MODE}\n")

#
# The phoneME stack arrives as prebuilt archives, for the same reason as on the ESP32-S3:
# its build generates its own sources -- the ROM image, the natives table, the merged
# compilation units -- with tools that run during that build, so there is no file list to
# hand to CMake. scripts/75 produces them.
#
set(PME_MIDP "$ENV{MIDP_BUILD}"     CACHE PATH "MIDP build output")
set(PME_JC   "$ENV{JAVACALL_OUT}"   CACHE PATH "javacall build output")
set(PME_SRC  "${CMAKE_CURRENT_LIST_DIR}/../..")
# Only the ams build needs this, for kni.h -- midpCommandState.h includes it.
set(CLDC_DIST "$ENV{CLDC_DIST_DIR}" CACHE PATH "CLDC dist (for kni.h)")

target_include_directories(micromidp PRIVATE
    # Ahead of the system headers on purpose: this supplies the <dirent.h> that newlib's
    # bare configuration replaces with an #error.
    "${CMAKE_CURRENT_LIST_DIR}/include"
    "${CMAKE_CURRENT_LIST_DIR}/../common/include"
    "${CMAKE_CURRENT_LIST_DIR}/../../vendor/littlefs"
    "${PME_JC}/inc"
    "${CMAKE_CURRENT_LIST_DIR}/../../javacall/implementation/common"
    # vkvm_synth.h and vkvm_media.h -- the two contracts the audio stack meets at. They live
    # beside the MMAPI implementation rather than in common/ because that is what they are
    # part of; audio_synth.c and main.c are the only things here that include them.
    "${CMAKE_CURRENT_LIST_DIR}/../../javacall/implementation/jsr135_mmapi")

#
# MIDP's own headers, for the application manager only.
#
# Everything else here talks to the VM through javacall, which is the point of the port
# layer. The manager is the exception: restarting the VM with what MIDP recorded means
# reading MIDP's command state, and that type is not part of any javacall interface.
#
# Added conditionally so that a midlet-mode build keeps the smaller surface, and so the
# dependency is visible as belonging to this feature rather than to the target.
#
if(VKVM_BOOT_MODE STREQUAL "ams")
    if(NOT EXISTS "${CLDC_DIST}/include/kni.h")
        message(FATAL_ERROR
            "VKVM_BOOT_MODE=ams needs the CLDC dist for kni.h, and '${CLDC_DIST}' does not "
            "have it. Set CLDC_DIST_DIR the way scripts/build-phoneme-rp2350.sh does.")
    endif()
    target_include_directories(micromidp PRIVATE
        "${CLDC_DIST}/include"
        "${PME_SRC}/midp/src/ams/ams_base_cldc/include"
        "${PME_SRC}/midp/src/ams/suitestore/common_api/include"
        "${PME_SRC}/midp/src/core/string/include"
        "${PME_SRC}/midp/src/core/global_status/include"
        "${PME_SRC}/midp/src/core/storage/include"
        "${PME_SRC}/pcsl/string"
        "${PME_SRC}/pcsl/include"
        "${PME_SRC}/pcsl/types"
        # pcsl stores strings as UTF-16; that choice picks this header.
        "${PME_SRC}/pcsl/string/utf16"
        # java_types.h picks a per-platform java_types_md.h. The ESP32-S3 target takes it
        # from pcsl's build output; here it comes straight from the source tree, because
        # the RP2350 pcsl build does not stage an inc/ and the file is not generated.
        "${PME_SRC}/pcsl/types/javacall_arm_gcc"
        # Generated during the MIDP build, not in the source tree.
        "${PME_MIDP}/generated")
endif()

#
# THE FIRMWARE AND THE LIBRARIES HAVE TO AGREE ABOUT SOUND.
#
# javanotify_on_media_notification only exists in libjvm.a when MIDP was built with
# USE_JSR_135, and this port's multimedia.c calls it when VKVM_MMAPI_EVENTS is 1. The two
# are set together by scripts/build-phoneme-rp2350.sh from VKVM_JSR135 -- and nothing has
# ever checked that the firmware asking for sound is linked against a stack that has it.
#
# Getting it wrong is not a warning. An audio firmware against a library without JSR-135
# does not link. A NO-audio firmware against a library WITH it links perfectly and then
# does not fit: the 25KB of static RAM JSR-135 costs leaves the 288KB pool 11KB short, and
# the board reports it as a failure to allocate, which reads as a heap that is too big
# rather than as a stack that is the wrong one.
#
# nm is the honest question, asked of the actual archive about to be linked.
#
find_program(_vkvm_nm NAMES arm-none-eabi-nm nm)
if(_vkvm_nm AND EXISTS "${PME_MIDP}/bin/armthumb/libjvm.a")
    execute_process(COMMAND "${_vkvm_nm}" "${PME_MIDP}/bin/armthumb/libjvm.a"
                    OUTPUT_VARIABLE _vkvm_syms ERROR_QUIET)
    if(_vkvm_syms MATCHES "T javanotify_on_media_notification")
        set(_vkvm_lib_audio 1)
    else()
        set(_vkvm_lib_audio 0)
    endif()
    if(NOT _vkvm_audio EQUAL _vkvm_lib_audio)
        message(FATAL_ERROR
            "this firmware is being built with audio=${_vkvm_audio} and ${PME_MIDP} was "
            "built with JSR-135=${_vkvm_lib_audio}. They have to match.\n"
            "  sound:    VKVM_JSR135=1 scripts/build-phoneme-rp2350.sh\n"
            "  no sound: VKVM_JSR135=0 scripts/build-phoneme-rp2350.sh\n"
            "and point MIDP_BUILD/JAVACALL_OUT at the matching output. A no-audio firmware "
            "against a JSR-135 library LINKS and then runs out of memory, which is why this "
            "is an error and not a warning.")
    endif()
endif()

#
# WHICH SYNTHESISER: THE BUILT-IN ONE, OR micro-smaf-synth.
#
# The default (psg) is jsr135_mmapi/synth.c inside libjavacall.a, as before. VKVM_SYNTH=mss
# builds micro-smaf-synth from MSS_DIR in its place, through targets/common/synth_mss.c. The
# two meet at link time: synth_mss.o is linked ahead of libjavacall.a and defines every
# vkvm_synth_* symbol, so the archive's synth.o is never pulled in, and the phoneME stack is
# the same for both. It needs sound ON, because without an amplifier nothing renders.
#
# MEMORY, which is why this is not the default on every board. The arena is the engine's
# two regions in one array: 8 KB of per-voice state at 16 voices, then room for the clip
# (an event is 8 bytes; the longest clip measured, 5,800 events, is 47 KB). With
# VKVM_MSS_RAM=all the tables the renderer reads and its inner loops live in SRAM as well,
# another 36 KB and 5 KB. Measured on an RP2350 at 48 kHz stereo, that is what makes the
# render about 40 % cheaper than reading them through the flash cache (docs/AUDIO.md). A
# board with no PSRAM has about 40 KB to spare with sound on, so it can take mss only with
# VKVM_MSS_RAM=none and a small VKVM_SYNTH_ARENA_BYTES; a PSRAM board with the heap there
# has room for the whole thing.
#
set(VKVM_SYNTH "psg" CACHE STRING "Synthesiser: psg (built in) or mss (micro-smaf-synth from MSS_DIR)")
set(MSS_DIR "${CMAKE_CURRENT_LIST_DIR}/../../third_party/micro-smaf-synth" CACHE PATH
    "micro-smaf-synth checkout, for VKVM_SYNTH=mss")
set(VKVM_MSS_RAM "all" CACHE STRING "VKVM_SYNTH=mss: keep the engine's tables and inner loops in SRAM (all), the tables only (data), the inner loops only (code) or neither (none)")
set(VKVM_MSS_PROFILE "" CACHE FILEPATH "VKVM_SYNTH=mss: a micro-smaf-synth profile block (.mspf) to embed in place of the engine's own voice data")
set(VKVM_SYNTH_VOICES "" CACHE STRING "FM voices. Empty = 8 for psg, 16 for mss")
set(VKVM_SYNTH_ARENA_BYTES "" CACHE STRING "Synthesiser arena in bytes. Empty = the default of audio_synth.c for psg, 65536 for mss")
if(VKVM_SYNTH STREQUAL "mss")
    if(NOT _vkvm_audio)
        message(FATAL_ERROR "VKVM_SYNTH=mss needs sound: pass -DVKVM_AUDIO=ON (and a phoneME with JSR-135)")
    endif()
    if(NOT EXISTS "${MSS_DIR}/mss.mk")
        message(FATAL_ERROR "VKVM_SYNTH=mss needs MSS_DIR to be a micro-smaf-synth checkout; '${MSS_DIR}' has no mss.mk")
    endif()
    include("${MSS_DIR}/cmake/mss_sources.cmake")
    mss_read_source_names("${MSS_DIR}" _mss_names)
    set(_mss_srcs "")
    foreach(_n IN LISTS _mss_names)
        list(APPEND _mss_srcs "${MSS_DIR}/src/${_n}")
    endforeach()
    add_library(mss_engine STATIC ${_mss_srcs})
    target_include_directories(mss_engine PUBLIC "${MSS_DIR}/include")
    target_compile_options(mss_engine PRIVATE -O2 -Wall -Wextra)
    if(VKVM_MSS_RAM STREQUAL "data" OR VKVM_MSS_RAM STREQUAL "all")
        target_compile_definitions(mss_engine PRIVATE MSS_RAM_DATA)
    endif()
    if(VKVM_MSS_RAM STREQUAL "all" OR VKVM_MSS_RAM STREQUAL "code")
        target_compile_definitions(mss_engine PRIVATE MSS_RAM_CODE)
    endif()
    target_sources(micromidp PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../common/synth_mss.c)
    if(NOT VKVM_MSS_PROFILE STREQUAL "")
        get_filename_component(_mss_profile "${VKVM_MSS_PROFILE}" ABSOLUTE)
        if(NOT EXISTS "${_mss_profile}")
            message(FATAL_ERROR "VKVM_MSS_PROFILE: no such file: ${_mss_profile}")
        endif()
        target_sources(micromidp PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../common/mss_profile_blob.c)
        set_source_files_properties(${CMAKE_CURRENT_LIST_DIR}/../common/mss_profile_blob.c PROPERTIES
            COMPILE_DEFINITIONS "VKVM_MSS_PROFILE_PATH=\"${_mss_profile}\""
            OBJECT_DEPENDS "${_mss_profile}")
        message(STATUS "micromidp: voice data from ${_mss_profile}")
    endif()
    target_link_libraries(micromidp mss_engine)
    if(VKVM_SYNTH_VOICES STREQUAL "")
        set(VKVM_SYNTH_VOICES 16)
    endif()
    if(VKVM_SYNTH_ARENA_BYTES STREQUAL "")
        set(VKVM_SYNTH_ARENA_BYTES 65536)
    endif()
    message(STATUS "micromidp: synthesiser mss from ${MSS_DIR}, ${VKVM_SYNTH_VOICES} voices, arena ${VKVM_SYNTH_ARENA_BYTES} bytes, RAM ${VKVM_MSS_RAM}")
    # A board with no PSRAM keeps the pool, the frame buffer and this arena in the same
    # 520 KB. pico2.h budgets a 240 KB pool next to a 176x220 frame buffer, and the arena is
    # 25 KB bigger than the built-in synthesiser's, so that does not fit any more.
    file(READ "${CMAKE_CURRENT_LIST_DIR}/boards/${VKVM_BOARD}.h" _vkvm_board_mem)
    if(_vkvm_board_mem MATCHES "#define[ \t]+VKVM_HAS_PSRAM[ \t]+0")
        if(NOT VKVM_SCREEN OR VKVM_SCREEN STREQUAL "176x220")
            message(WARNING "VKVM_SYNTH=mss on ${VKVM_BOARD}, which has no PSRAM: the arena (${VKVM_SYNTH_ARENA_BYTES} bytes) "
                "does not fit next to a 240 KB pool and a 176x220 frame buffer. Pass -DVKVM_SCREEN=128x160 "
                "(36 KB less) and -DVKVM_MSS_RAM=none -DVKVM_SYNTH_ARENA_BYTES=40960; docs/AUDIO.md has the arithmetic.")
        endif()
        if(VKVM_MSS_RAM STREQUAL "all" OR VKVM_MSS_RAM STREQUAL "data")
            message(WARNING "VKVM_MSS_RAM=${VKVM_MSS_RAM} puts 36-41 KB of tables in SRAM; ${VKVM_BOARD} has no PSRAM to give it back.")
        endif()
    endif()
elseif(NOT VKVM_SYNTH STREQUAL "psg")
    message(FATAL_ERROR "VKVM_SYNTH must be psg or mss, not '${VKVM_SYNTH}'")
endif()
if(NOT VKVM_SYNTH_VOICES STREQUAL "")
    target_compile_definitions(micromidp PRIVATE VKVM_SYNTH_VOICES=${VKVM_SYNTH_VOICES})
endif()
if(NOT VKVM_SYNTH_ARENA_BYTES STREQUAL "")
    target_compile_definitions(micromidp PRIVATE VKVM_SYNTH_ARENA_BYTES=${VKVM_SYNTH_ARENA_BYTES})
endif()

target_link_libraries(micromidp
    pico_stdlib
    hardware_flash
    hardware_sync
    hardware_pio
    hardware_spi
    hardware_i2c
    hardware_dma
    hardware_pwm
    # The second core, and the one thing that has to happen before it may be started: every
    # flash write goes through pico_flash's flash_safe_execute, which parks core 1 in a
    # handler that lives in RAM for the duration. Without it, a MIDlet saving a high score
    # takes the chip down. See lfs_flash.c and docs/AUDIO.md rule 5.
    pico_multicore
    pico_flash
    #
    # A group, because the VM calls javacall and javacall calls back into the VM through
    # the javanotify_* entry points; neither archive can come second. The Pico SDK puts a
    # component's own libraries at the end of the link line, which on the ESP32-S3 meant
    # references OUT of these archives went unresolved -- here newlib is already last, so
    # only the mutual pair needs grouping.
    #
    -Wl,--start-group
    "${PME_MIDP}/bin/armthumb/libjvm.a"
    "${PME_JC}/lib/libjavacall.a"
    -Wl,--end-group)

# stdout over USB CDC: one cable for power, flashing and the log. The ESP32-S3 port uses a
# UART because that is ESP-IDF's default; this chip has native USB, so it needs no pins.
#
# Keep every section the archives bring in.
#
# The SDK links with --gc-sections and this project compiles the VM with
# -ffunction-sections, which together dropped MIDP's display and AMS code: nothing the
# linker can see refers to it, because it is reached through tables and events. The result
# links cleanly and starts a VM that ends in one timeslice, which looks like a VM problem.
# The desktop build, which does not garbage-collect sections, keeps them.
#
target_link_options(micromidp PRIVATE -Wl,--no-gc-sections)

pico_enable_stdio_usb(micromidp 1)
pico_enable_stdio_uart(micromidp 0)
pico_add_extra_outputs(micromidp)

#
# THE PROGRAM MUST END BELOW THE FILESYSTEM, AND NOTHING USED TO CHECK.
#
# The filesystem starts at VKVM_FS_OFFSET_KB. A program that grows past it is not rejected
# anywhere: the image tool places the filesystem on top of the program's tail, and the board
# boots until the first function that lives there is called. VKVM_SYNTH=mss is 300 KB larger
# than psg (the drum samples are 234 KB of it), so the limit that held before is exceeded
# without anyone having asked for a bigger program.
#
file(WRITE "${CMAKE_BINARY_DIR}/check_program_size.cmake" [=[
file(SIZE "${BIN}" _size)
math(EXPR _limit "${LIMIT_KB} * 1024")
if(_size GREATER _limit)
    math(EXPR _over "(${_size} - ${_limit} + 1023) / 1024")
    message(FATAL_ERROR
        "the program is ${_size} bytes and the filesystem starts at ${LIMIT_KB} KB: it is ${_over} KB over. "
        "Raise VKVM_FS_OFFSET_KB (the filesystem gets smaller by the same amount) or build a smaller program.")
endif()
math(EXPR _kb "${_size} / 1024")
message(STATUS "program ${_kb} KB of ${LIMIT_KB} KB")
]=])
add_custom_command(TARGET micromidp POST_BUILD
    COMMAND ${CMAKE_COMMAND} -DBIN=$<TARGET_FILE_DIR:micromidp>/micromidp.bin -DLIMIT_KB=${VKVM_FS_OFFSET_KB}
            -P "${CMAKE_BINARY_DIR}/check_program_size.cmake"
    VERBATIM)
