#
# WHICH SYNTHESISER: THE BUILT-IN ONE, OR micro-smaf-synth.
#
# The default (psg) is the one inside libjavacall.a. VKVM_SYNTH=mss compiles micro-smaf-synth
# from MSS_DIR into this component instead, with targets/common/synth_mss.c, which defines
# every vkvm_synth_* symbol ahead of the archive so the archive's synth.o is never pulled in
# (docs/AUDIO.md). The phoneME stack is the same for both. Sound has to be on, and the
# render runs in the audio task on core 1; synth_mss.c's guard keeps a load on the VM core
# from overlapping it.
#
# The arena is the engine's two regions in one array: about 8 KB of per-voice state at 16
# voices and room for the loaded clip (8 bytes an event). 64 KB holds the longest clip
# measured (5,800 events). It is internal RAM; the tables and the drum samples are read from
# flash through the cache, which the ESP32-S3 measurement (48 kHz stereo, 16 voices, one
# core: 15-36 % mean) already includes.
#
set(VKVM_SYNTH "psg" CACHE STRING "Synthesiser: psg (built in) or mss (micro-smaf-synth from MSS_DIR)")
set(MSS_DIR "${CMAKE_CURRENT_LIST_DIR}/../../../third_party/micro-smaf-synth" CACHE PATH
    "micro-smaf-synth checkout, for VKVM_SYNTH=mss")
set(VKVM_MSS_PROFILE "" CACHE FILEPATH "VKVM_SYNTH=mss: a micro-smaf-synth profile block (.mspf) to embed in place of the engine's own voice data")
set(VKVM_SYNTH_VOICES "" CACHE STRING "FM voices. Empty = 8 for psg, 16 for mss")
set(VKVM_SYNTH_ARENA_BYTES "" CACHE STRING "Synthesiser arena in bytes. Empty = the default of audio_synth.c for psg, 65536 for mss")
set(_vkvm_synth_srcs "")
set(_vkvm_synth_inc "")
if(VKVM_SYNTH STREQUAL "mss")
    if(NOT EXISTS "${MSS_DIR}/mss.mk")
        message(FATAL_ERROR "VKVM_SYNTH=mss needs MSS_DIR to be a micro-smaf-synth checkout; '${MSS_DIR}' has no mss.mk")
    endif()
    include("${MSS_DIR}/cmake/mss_sources.cmake")
    mss_read_source_names("${MSS_DIR}" _mss_names)
    foreach(_n IN LISTS _mss_names)
        list(APPEND _vkvm_synth_srcs "${MSS_DIR}/src/${_n}")
    endforeach()
    list(APPEND _vkvm_synth_srcs "${CMAKE_CURRENT_LIST_DIR}/../../common/synth_mss.c")
    if(NOT VKVM_MSS_PROFILE STREQUAL "")
        get_filename_component(_mss_profile "${VKVM_MSS_PROFILE}" ABSOLUTE)
        if(NOT EXISTS "${_mss_profile}")
            message(FATAL_ERROR "VKVM_MSS_PROFILE: no such file: ${_mss_profile}")
        endif()
        set(_mss_blob_src "${CMAKE_CURRENT_LIST_DIR}/../../common/mss_profile_blob.c")
        list(APPEND _vkvm_synth_srcs "${_mss_blob_src}")
        set_source_files_properties("${_mss_blob_src}" PROPERTIES
            COMPILE_DEFINITIONS "VKVM_MSS_PROFILE_PATH=\"${_mss_profile}\""
            OBJECT_DEPENDS "${_mss_profile}")
        message(STATUS "micromidp: voice data from ${_mss_profile}")
    endif()
    list(APPEND _vkvm_synth_inc "${MSS_DIR}/include")
    if(VKVM_SYNTH_VOICES STREQUAL "")
        set(VKVM_SYNTH_VOICES 16)
    endif()
    if(VKVM_SYNTH_ARENA_BYTES STREQUAL "")
        set(VKVM_SYNTH_ARENA_BYTES 65536)
    endif()
    message(STATUS "micromidp: synthesiser mss from ${MSS_DIR}, ${VKVM_SYNTH_VOICES} voices, arena ${VKVM_SYNTH_ARENA_BYTES} bytes")
elseif(NOT VKVM_SYNTH STREQUAL "psg")
    message(FATAL_ERROR "VKVM_SYNTH must be psg or mss, not '${VKVM_SYNTH}'")
endif()

#
# The phoneME stack arrives as prebuilt archives, not as sources.
#
# It has to: the VM's build generates its own sources (the ROM image, the natives table,
# the merged compilation units) with tools that run on the host during that build, so there
# is no file list CMake could be handed. scripts/70 produces the archives; this links them.
#
idf_component_register(SRCS "main.c" "panel.c" "keys.c" "led.c" "i2c.c" "audio.c"
                            "../../common/audio_tone.c"
                            "../../common/audio_synth.c"
                            "../../common/vkvm_ams.c"
                            "../../common/vkvm_splash.c"
                            "../../common/vkvm_core1.c"
                            "../../common/keys_gpio.c"
                            ${_vkvm_synth_srcs}
                       #
                       # jsr135_mmapi is on the path for vkvm_synth.h and vkvm_media.h.
                       # The synthesiser itself is not compiled here -- it is inside the
                       # javacall archive, because it lives in the javacall tree and the
                       # phoneME build takes that whole directory. Only the two headers
                       # are needed on this side, by common/audio_synth.c.
                       #
                       INCLUDE_DIRS "." "../../common/include"
                                    "../../../javacall/implementation/jsr135_mmapi"
                                    ${_vkvm_synth_inc}
                       #
                       # vfs for ftruncate, esp_rom because it is what supplies
                       # __wrap_longjmp -- the whole image is linked with
                       # -Wl,--wrap=longjmp, so every reference to longjmp anywhere,
                       # including inside the VM's archive, resolves to a symbol that
                       # component provides. Without the dependency our archives are
                       # ordered ahead of it and the reference goes unresolved.
                       #
                       REQUIRES spiffs esp_timer vfs esp_rom pthread
                                driver esp_driver_spi esp_driver_gpio esp_driver_rmt
                                esp_driver_i2c esp_driver_i2s)

#
# vkvm_font.h, for the install screen.
#
# The port layer carries a compiled-in ASCII font for overlays that exist before MIDP does,
# which is exactly what that screen is; the font itself is already inside libjavacall.a.
#
# A SEPARATE STATEMENT RATHER THAN A LINE IN INCLUDE_DIRS ABOVE. Everything that needs a
# header ends up appending to that one line, and two branches doing so is a merge conflict
# with nothing behind it -- which is what happened between this and the audio work.
#
target_include_directories(${COMPONENT_LIB} PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}/../../../javacall/implementation/common")

set(VKVM_AUDIO_LEVEL_PERCENT "" CACHE STRING "Output level in percent of full scale (100 = unity, 50 = -6 dB). Empty = unity")
if(VKVM_AUDIO_LEVEL_PERCENT)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE VKVM_AUDIO_LEVEL_PERCENT=${VKVM_AUDIO_LEVEL_PERCENT})
endif()
if(NOT VKVM_SYNTH_VOICES STREQUAL "")
    target_compile_definitions(${COMPONENT_LIB} PRIVATE VKVM_SYNTH_VOICES=${VKVM_SYNTH_VOICES})
endif()
if(NOT VKVM_SYNTH_ARENA_BYTES STREQUAL "")
    target_compile_definitions(${COMPONENT_LIB} PRIVATE VKVM_SYNTH_ARENA_BYTES=${VKVM_SYNTH_ARENA_BYTES})
endif()

set(PME_MIDP  "$ENV{MIDP_BUILD}"  CACHE PATH "MIDP build output")
set(PME_JC    "$ENV{JAVACALL_OUT}" CACHE PATH "javacall build output")
set(PME_PCSL  "$ENV{PCSL_OUT}"     CACHE PATH "pcsl build output")
set(CLDC_DIST "$ENV{CLDC_DIST_DIR}" CACHE PATH "CLDC dist (for kni.h)")

#
# The board's pins reach the sources as a macro, the same mechanism the RP2350 target
# uses: vkvm_pins.h includes whatever this names and then checks that it said everything.
#
set(VKVM_BOARD "esp32s3-zero" CACHE STRING "Board: see ../boards/")
if(NOT EXISTS "${CMAKE_CURRENT_LIST_DIR}/../boards/${VKVM_BOARD}.h")
    message(FATAL_ERROR "unknown board '${VKVM_BOARD}' -- no ../boards/${VKVM_BOARD}.h")
endif()
message(STATUS "micromidp: board ${VKVM_BOARD}")

#
# What the board does when it starts.
#
#   midlet  install the manifest's first jar and run it. One application, no menu.
#   ams     install everything and hand the screen to MIDP's application manager.
#
# AMS needs soft keys -- its menus live on them -- so a board without them should stay on
# "midlet". That is a wiring fact, not a preference, and is why this is not simply on.
#
set(VKVM_BOOT_MODE "midlet" CACHE STRING "Boot into: midlet or ams")
if(VKVM_BOOT_MODE STREQUAL "ams")
    target_compile_definitions(${COMPONENT_LIB} PRIVATE VKVM_BOOT_AMS=1)
elseif(NOT VKVM_BOOT_MODE STREQUAL "midlet")
    message(FATAL_ERROR "VKVM_BOOT_MODE must be 'midlet' or 'ams', not '${VKVM_BOOT_MODE}'")
endif()
message(STATUS "micromidp: boot mode ${VKVM_BOOT_MODE}")

if(VKVM_JAPANESE_FONT_PROFILE)
    if(NOT VKVM_JAPANESE_FONT_PROFILE STREQUAL "compact" AND
       NOT VKVM_JAPANESE_FONT_PROFILE STREQUAL "standard" AND
       NOT VKVM_JAPANESE_FONT_PROFILE STREQUAL "roomy")
        message(FATAL_ERROR "VKVM_JAPANESE_FONT_PROFILE must be compact, standard, roomy, or empty")
    endif()
    target_compile_definitions(${COMPONENT_LIB} PRIVATE
        VKVM_JAPANESE_FONT_PROFILE="${VKVM_JAPANESE_FONT_PROFILE}")
endif()

# Reinstall even when the storage says it has been installed already. For a filesystem
# that has ended up holding a suite store without the suites -- see list_storage().
#
# Which controller. panel.c has always supported both -- the two speak the same MIPI DCS
# commands and differ only in the wake-up sequence, the MADCTL colour order and whether
# INVON is normal -- but until now there was no way to say so from the command line, so
# reaching the ST7789 path meant editing a source file. The RP2350 target has had this
# option all along; this is the same one.
#
# ST7789 covers the seven-pin 2.0" modules (GMT020-02-7P and its relatives): 240x320, IPS,
# ST7789V. Those have no backlight pin, which is a separate matter -- see VKVM_PIN_LCD_BL
# in the board header and the note in panel.c.
#
set(VKVM_PANEL "ILI9341" CACHE STRING "Display controller: ILI9341, ST7789 or ST7735S")

#
# The glass, as opposed to the controller.
#
# ST7789 IS SOLD AS 240x320, 240x240 AND 170x320 BEHIND THE SAME CHIP, and the chip always
# has 240x320 of RAM -- the smaller panels are a window onto it, at an offset the module
# decides. So the controller does not tell you the size and neither does probing it.
#
# Getting this wrong is quiet: the driver keeps writing 240x320, the panel shows whatever
# part of that it covers, and everything below the glass is simply never seen. On the
# application manager that reads as "the list works but the entries near the bottom do
# nothing", which is a plausible description of a completely different bug.
#
# A 240x240 module is usually PANEL_H=240 with ROW_OFFSET 0 or 80 depending on which way
# up it is mounted; try 0 first. Leave these empty for a 240x320.
#
#
# A full-panel test pattern at boot, four seconds, then gone.
#
# It answers one question that nothing else can: when only part of the screen has content
# on it, is the panel not receiving the lower rows, or is the canvas not drawing there?
# Those look identical and reasoning does not separate them.
#
set(VKVM_PANEL_WINDOW_GAP_US "" CACHE STRING "Microseconds between the window command and the pixels")
set(VKVM_PANEL_GAP_FRAMES "" CACHE STRING "How many frames get that gap. 0 = every frame")
if(NOT VKVM_PANEL_WINDOW_GAP_US STREQUAL "")
    target_compile_definitions(${COMPONENT_LIB} PRIVATE VKVM_PANEL_WINDOW_GAP_US=${VKVM_PANEL_WINDOW_GAP_US})
endif()
if(NOT VKVM_PANEL_GAP_FRAMES STREQUAL "")
    target_compile_definitions(${COMPONENT_LIB} PRIVATE VKVM_PANEL_GAP_FRAMES=${VKVM_PANEL_GAP_FRAMES})
endif()
set(VKVM_PANEL_TRACE_FRAMES "" CACHE STRING "Log this many frames' geometry at startup")
# NOT if(VKVM_PANEL_TRACE_FRAMES): CMake reads "0" as false, so asking for no delay at all
# silently got the default instead -- which is exactly the value a bisection
# needs to be able to set.
if(NOT VKVM_PANEL_TRACE_FRAMES STREQUAL "")
    target_compile_definitions(${COMPONENT_LIB} PRIVATE VKVM_PANEL_TRACE_FRAMES=${VKVM_PANEL_TRACE_FRAMES})
endif()
set(VKVM_PANEL_SLPOUT_MS "" CACHE STRING "Settling after SLPOUT, ms (default 120)")
# NOT if(VKVM_PANEL_SLPOUT_MS): CMake reads "0" as false, so asking for no delay at all
# silently got the default instead -- which is exactly the value a bisection
# needs to be able to set.
if(NOT VKVM_PANEL_SLPOUT_MS STREQUAL "")
    target_compile_definitions(${COMPONENT_LIB} PRIVATE PANEL_SLPOUT_MS=${VKVM_PANEL_SLPOUT_MS})
endif()
set(VKVM_PANEL_SETTLE_MS "" CACHE STRING "Extra settling after DISPON, ms (default 500)")
# NOT if(VKVM_PANEL_SETTLE_MS): CMake reads "0" as false, so asking for no delay at all
# silently got the default instead -- which is exactly the value a bisection
# needs to be able to set.
if(NOT VKVM_PANEL_SETTLE_MS STREQUAL "")
    target_compile_definitions(${COMPONENT_LIB} PRIVATE PANEL_SETTLE_MS=${VKVM_PANEL_SETTLE_MS})
endif()
set(VKVM_PANEL_WARMUP_MS "" CACHE STRING "Wait this many ms after panel init, before the first frame")
if(NOT VKVM_PANEL_WARMUP_MS STREQUAL "")
    target_compile_definitions(${COMPONENT_LIB} PRIVATE VKVM_PANEL_WARMUP_MS=${VKVM_PANEL_WARMUP_MS})
    message(STATUS "micromidp: panel warm-up ${VKVM_PANEL_WARMUP_MS} ms")
endif()

option(VKVM_DISABLE_AUDIO "Leave the audio task out entirely (panel bisection)" OFF)
if(VKVM_DISABLE_AUDIO)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE VKVM_DISABLE_AUDIO=1)
    message(STATUS "micromidp: audio disabled")
endif()

option(VKVM_PANEL_TEST "Draw a full-panel test grid at boot" OFF)
set(VKVM_PANEL_TEST_MS "" CACHE STRING "How long to hold the grid, ms. 0 = forever, and the VM never starts")
if(NOT VKVM_PANEL_TEST_MS STREQUAL "")
    target_compile_definitions(${COMPONENT_LIB} PRIVATE VKVM_PANEL_TEST_MS=${VKVM_PANEL_TEST_MS})
endif()
if(VKVM_PANEL_TEST)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE VKVM_PANEL_TEST=1)
    message(STATUS "micromidp: panel test pattern at boot")
endif()

set(VKVM_PANEL_W "" CACHE STRING "Visible panel width in pixels (blank = the controller's)")
set(VKVM_PANEL_H "" CACHE STRING "Visible panel height in pixels (blank = the controller's)")
set(VKVM_PANEL_COL_OFFSET "" CACHE STRING "Where the glass starts inside the controller, X")
set(VKVM_PANEL_ROW_OFFSET "" CACHE STRING "Where the glass starts inside the controller, Y")
if(VKVM_PANEL_W)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE PANEL_WIDTH=${VKVM_PANEL_W})
endif()
if(VKVM_PANEL_H)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE PANEL_HEIGHT=${VKVM_PANEL_H})
endif()
if(VKVM_PANEL_COL_OFFSET)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE PANEL_COL_OFFSET=${VKVM_PANEL_COL_OFFSET})
endif()
if(VKVM_PANEL_ROW_OFFSET)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE PANEL_ROW_OFFSET=${VKVM_PANEL_ROW_OFFSET})
endif()
if(VKVM_PANEL_W OR VKVM_PANEL_H)
    message(STATUS "micromidp: panel glass ${VKVM_PANEL_W}x${VKVM_PANEL_H} "
                   "at +${VKVM_PANEL_COL_OFFSET}+${VKVM_PANEL_ROW_OFFSET}")
endif()
if(VKVM_PANEL STREQUAL "ST7789")
    target_compile_definitions(${COMPONENT_LIB} PRIVATE VKVM_PANEL_ST7789=1)
elseif(VKVM_PANEL STREQUAL "ST7735S")
    target_compile_definitions(${COMPONENT_LIB} PRIVATE VKVM_PANEL_ST7735S=1)
elseif(VKVM_PANEL STREQUAL "ILI9341")
    target_compile_definitions(${COMPONENT_LIB} PRIVATE VKVM_PANEL_ILI9341=1)
else()
    message(FATAL_ERROR "VKVM_PANEL must be ILI9341, ST7789 or ST7735S, not '${VKVM_PANEL}'")
endif()
message(STATUS "micromidp: panel ${VKVM_PANEL}")

# Panel SPI clock. 40 is the default and is known to work; 80 is the IO_MUX ceiling and is
# worth trying because at 240x320 the transfer alone is 30.7ms per frame at 40MHz, which is
# a 32fps ceiling before anything is drawn. panel.c reports the clock the hardware actually
# settled on, which is not always the one requested.
set(VKVM_PANEL_MHZ "" CACHE STRING "Panel SPI clock in MHz. Empty = the driver default (40)")
if(VKVM_PANEL_MHZ)
    math(EXPR _vkvm_baud "${VKVM_PANEL_MHZ} * 1000000")
    target_compile_definitions(${COMPONENT_LIB} PRIVATE PANEL_BAUD=${_vkvm_baud})
    message(STATUS "micromidp: panel SPI ${VKVM_PANEL_MHZ} MHz")
endif()

#
# A test tone at boot, for checking the amplifier before there is a synthesiser.
# See the first acceptance criterion in docs/AUDIO.md. Off by default: a board that hums
# on every boot is worse than one that is silent.
#
set(VKVM_AUDIO_RATE "" CACHE STRING "I2S sample rate; sets BCLK. Empty = 22050")
if(VKVM_AUDIO_RATE)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE VKVM_AUDIO_RATE=${VKVM_AUDIO_RATE})
    message(STATUS "micromidp: audio rate ${VKVM_AUDIO_RATE} Hz")
endif()

#
# Three notes through the SYNTHESISER at boot, as opposed to VKVM_AUDIO_TONE below which
# bypasses it. The pair bisects "the amplifier works" from "the synthesiser works on this
# processor", which listening to a MIDlet cannot do.
#
option(VKVM_AUDIO_SELFTEST "Play three notes through the synthesiser at boot" OFF)
if(VKVM_AUDIO_SELFTEST)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE VKVM_AUDIO_SELFTEST=1)
    message(STATUS "micromidp: synthesiser self-test at boot")
endif()

set(VKVM_AUDIO_TONE "" CACHE STRING "Play this many Hz forever at boot, e.g. 440")
if(VKVM_AUDIO_TONE)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE VKVM_AUDIO_TONE_HZ=${VKVM_AUDIO_TONE})
    message(STATUS "micromidp: boot tone ${VKVM_AUDIO_TONE} Hz")
endif()

option(VKVM_FORCE_INSTALL "Reinstall suites even if the store looks populated" OFF)
if(VKVM_FORCE_INSTALL)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE VKVM_FORCE_INSTALL=1)
    message(STATUS "micromidp: forcing reinstall")
endif()

#
# The J2ME screen size, as WIDTHxHEIGHT.
#
# Empty leaves the default compiled into main.c. On a board with PSRAM this is free to
# choose; on one without, the frame buffer competes with the VM for internal SRAM and the
# arithmetic in docs/MEMORY.md applies.
#
#
# Which source this image came from, for the boot banner (main.c). The build script passes
# it, because inside the container a git worktree's metadata is out of reach; a plain
# idf.py build in a normal checkout asks git itself, as targets/rp2350/CMakeLists.txt does.
#
set(VKVM_BUILD_REV "" CACHE STRING "Source revision the image names. Empty = ask git")
if(VKVM_BUILD_REV)
    set(_vkvm_rev "${VKVM_BUILD_REV}")
else()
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
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE VKVM_BUILD_REV="${_vkvm_rev}")
message(STATUS "micromidp: source ${_vkvm_rev}")

set(VKVM_SCREEN "" CACHE STRING "J2ME canvas, e.g. 240x320. Empty = the target default")
if(VKVM_SCREEN)
    if(NOT VKVM_SCREEN MATCHES "^([0-9]+)x([0-9]+)$")
        message(FATAL_ERROR "VKVM_SCREEN must look like 240x320, not '${VKVM_SCREEN}'")
    endif()
    target_compile_definitions(${COMPONENT_LIB} PRIVATE
        SCREEN_W=${CMAKE_MATCH_1} SCREEN_H=${CMAKE_MATCH_2})
    message(STATUS "micromidp: screen ${CMAKE_MATCH_1}x${CMAKE_MATCH_2} "
                   "(frame buffer ${CMAKE_MATCH_1}*${CMAKE_MATCH_2}*2 bytes, from PSRAM)")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE
    VKVM_BOARD_HEADER="${CMAKE_CURRENT_LIST_DIR}/../boards/${VKVM_BOARD}.h")

#
# MIDP's own headers, for one thing: the command state.
#
# A single-isolate MIDP switches applications by recording what to run next, ending the
# VM, and expecting the native side to start it again -- see the loop in app_main. Reading
# what it recorded means reading MIDPCommandState, which is MIDP-internal and not exported
# to a dist directory, so the four headers it needs are named here.
#
# This is the only place the application looks inside MIDP rather than at javacall. It is
# on purpose and it is narrow: one accessor and one field.
#
set(PME_SRC "${CMAKE_CURRENT_LIST_DIR}/../../..")

target_include_directories(${COMPONENT_LIB} PRIVATE
    "${PME_JC}/inc"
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
    # java_types.h picks a per-platform java_types_md.h; pcsl's build output has it.
    "${PME_PCSL}/inc"
    "${CLDC_DIST}/include"
    # Generated during the MIDP build, not in the source tree.
    "${PME_MIDP}/generated"
    "${CMAKE_CURRENT_LIST_DIR}/../include"
    "${CMAKE_CURRENT_LIST_DIR}/../../common/include"
    "${CMAKE_CURRENT_LIST_DIR}/../../../javacall/implementation/common")

#
# libjvm.a already has CLDC, MIDP and pcsl merged into it (scripts/63-mergelib does what
# Sun's unpublished mergelib did). javacall stays separate because the VM build links it
# rather than merging it.
#
# --start-group, because the VM calls javacall and javacall calls back into the VM through
# the javanotify_* entry points. Neither archive can come second.
#
#
# The group has to contain the ESP-IDF libraries these archives call outward to, not just
# the archives themselves.
#
# The VM calls javacall and javacall calls back through javanotify_*, so neither of those
# two can come second -- that much is ordinary. What is less obvious is that they also call
# outward: ftruncate is in ESP-IDF's vfs component, and every longjmp in the image is
# rewritten to __wrap_longjmp by a link option esp_rom sets. Leaving those components
# outside the group leaves the references unresolved and reports them against libc
# functions in files that have nothing wrong with them.
#
target_link_libraries(${COMPONENT_LIB} PRIVATE
    #
    # FORCE THE I2C DRIVER OUT OF libmain.a, OR THE KEYPAD SILENTLY DOES NOTHING.
    #
    # keypad.c is shared by every target and carries WEAK defaults for the three bus
    # functions, so that boards with no expander link without knowing the file exists.
    # i2c.c overrides them -- and on the RP2350 that works, because CMake compiles it
    # straight into the executable and an object named in add_executable is always linked.
    #
    # Here main is a COMPONENT, so it is an archive, and an archive member is extracted
    # only to satisfy an undefined symbol. Nothing references vkvm_i2c_init: keypad.c
    # calls it, and keypad.c's own weak definition already satisfies that call. So the
    # member holding the real driver is never pulled, the weak stub returning -1 wins, and
    # the build is completely clean.
    #
    # --start-group does not help. It re-scans for UNDEFINED symbols, and there is no
    # undefined symbol here -- a weak definition is a definition.
    #
    # -u manufactures the undefined reference that makes the linker go looking. Verified
    # by nm: without it the image has "W vkvm_i2c_init", with it "T".
    #
    # THE SYMPTOM WITHOUT THIS IS ONE LOG LINE -- "keypad: no I2C; the twelve keys are
    # absent" -- WHICH READS AS A WIRING FAULT.
    #
    # ONE TOKEN, not "-u" followed by a name: CMake reads the second word of a two-word
    # entry as a library and emits --library=vkvm_i2c_init, which links and does nothing.
    # That is the same rule the note below the group states about relative paths, met
    # from the other direction. Forcing one of the three is enough -- extracting the
    # member brings all of them.
    -Wl,-u,vkvm_i2c_init
    -Wl,--start-group
    "${PME_MIDP}/bin/xtensa/libjvm.a"
    "${PME_JC}/lib/libjavacall.a"
    #
    # By ABSOLUTE path, and deliberately repeated.
    #
    # Absolute because CMake reads a bare relative string as a library NAME and turns it
    # into -lesp-idf/vfs/libvfs.a, which the linker then cannot find.
    #
    # CMake places these archives after every ESP-IDF one -- the generated link line has
    # them at position 1270 of 1276 -- so a reference OUT of them can never be resolved by
    # a one-pass linker, whatever the component REQUIRES say. Naming the four they call
    # into puts those inside this group as well. ESP-IDF does the same thing to itself,
    # repeating its own component archives eight times over rather than grouping them.
    #
    # ftruncate is in vfs; __wrap_longjmp in esp_rom, which is where every longjmp in the
    # image is sent by a link option that component sets; nanosleep is in main.c, in this
    # component, because ESP-IDF's newlib has no such call.
    #
    "${CMAKE_BINARY_DIR}/esp-idf/vfs/libvfs.a"
    "${CMAKE_BINARY_DIR}/esp-idf/esp_rom/libesp_rom.a"
    "${CMAKE_BINARY_DIR}/esp-idf/newlib/libnewlib.a"
    "${CMAKE_BINARY_DIR}/esp-idf/main/libmain.a"
    -Wl,--end-group)

#
# The storage partition's contents, built into an image so that one flash puts everything
# on the board. MIDP's lib/ has to be there before the VM starts -- it reads
# jwc_properties.ini on the way up -- and a jar the board cannot read is the same as no jar.
#
spiffs_create_partition_image(storage "${CMAKE_CURRENT_LIST_DIR}/../storage" FLASH_IN_PROJECT)
