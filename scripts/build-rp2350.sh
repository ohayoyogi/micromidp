#!/usr/bin/env bash
#
# Build the RP2350 firmware image against the libraries build-phoneme.sh produced.
#
# One of several targets; see docs/PORTING.md for the shape they share.
#
# Separate from that script because the libraries are built by phoneME's own make and the
# application by the Pico SDK's CMake -- keeping them apart means a change to src/main.c is
# a ten-second rebuild rather than a fifteen-minute one.
#
# Needs cmake 3.17+ (the Pico SDK's picotool package requires it); `pip3 install --user
# cmake` is the shortest path to one if the system package is older.
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
. "$HERE/scripts/lib/japanese-font.sh"

export PATH="$HOME/.local/bin:$PATH"
export PICO_SDK_PATH="${PICO_SDK_PATH:?clone raspberrypi/pico-sdk and point PICO_SDK_PATH at it}"
export MIDP_BUILD="${MIDP_BUILD:-/tmp/build-midp-rp2350}"
export JAVACALL_OUT="${JAVACALL_OUT:-$HERE/build-javacall-rp2350}"

for f in "$MIDP_BUILD/bin/armthumb/libjvm.a" "$JAVACALL_OUT/lib/libjavacall.a"; do
    if [ ! -f "$f" ]; then
        echo "missing $f -- run scripts/build-phoneme.sh first" >&2
        exit 1
    fi
done
if [ ! -d "$HERE/vendor/littlefs" ]; then
    echo "missing $HERE/vendor/littlefs -- git clone https://github.com/littlefs-project/littlefs vendor/littlefs" >&2
    exit 1
fi

#
# THE PREBUILT STACK IS NOT REBUILT BY THIS SCRIPT, AND EDITING javacall/ LOOKS LIKE IT IS.
#
# libjavacall.a comes from scripts/build-phoneme-rp2350.sh. Change a file under javacall/,
# run this, and everything succeeds while the change is simply absent -- which is how a
# heap that was supposed to move to PSRAM went on being allocated from SRAM, with no error
# anywhere and a log line that never printed.
#
JC_LIB="${JAVACALL_OUT:-}/lib/libjavacall.a"
if [ -f "$JC_LIB" ]; then
    if [ -n "$(find "$HERE/javacall" -newer "$JC_LIB" -name '*.c' -o -newer "$JC_LIB" -name '*.h' 2>/dev/null | head -1)" ]; then
        echo "" >&2
        echo "STOP: files under javacall/ are newer than $JC_LIB" >&2
        echo "      This script does not rebuild it. Run scripts/build-phoneme-rp2350.sh" >&2
        echo "      first, or the edit will be silently missing from the firmware." >&2
        echo "" >&2
        find "$HERE/javacall" -newer "$JC_LIB" \( -name '*.c' -o -name '*.h' \) -printf '        %p\n' 2>/dev/null | head -10 >&2
        exit 1
    fi
fi

FONT_METADATA="$JAVACALL_OUT/japanese-font-build.env"
if [ -f "$FONT_METADATA" ]; then
    archive_profile=$(sed -n 's/^profile=//p' "$FONT_METADATA")
    archive_set=$(sed -n 's/^set=//p' "$FONT_METADATA")
    archive_text=$(sed -n 's/^text=//p' "$FONT_METADATA")
    archive_signature=$(sed -n 's/^signature=//p' "$FONT_METADATA")
    requested_profile="${VKVM_JAPANESE_FONT_PROFILE:-}"
    explicit_font_request=0
    [ "${VKVM_JAPANESE_FONT_PROFILE+x}" = x ] && explicit_font_request=1
    [ "${VKVM_JAPANESE_FONT_SET+x}" = x ] && explicit_font_request=1
    [ "${VKVM_JAPANESE_FONT_TEXT_FILE+x}" = x ] && explicit_font_request=1
    if [ "${VKVM_JAPANESE_FONT_PROFILE+x}" = x ] && [ "$requested_profile" = legacy ]; then
        requested_profile=
    fi
    if [ "${VKVM_JAPANESE_FONT_PROFILE+x}" = x ] && [ "$requested_profile" != "$archive_profile" ]; then
        echo "Japanese font profile mismatch: archive=$archive_profile requested=$requested_profile" >&2
        exit 1
    elif [ -z "$requested_profile" ]; then
        VKVM_JAPANESE_FONT_PROFILE="$archive_profile"
    fi
    if [ "${VKVM_JAPANESE_FONT_SET+x}" = x ] && [ "${VKVM_JAPANESE_FONT_SET:-}" != "$archive_set" ]; then
        echo "Japanese font coverage mismatch: archive=$archive_set requested=${VKVM_JAPANESE_FONT_SET:-}" >&2
        exit 1
    fi
    if [ "${VKVM_JAPANESE_FONT_TEXT_FILE+x}" = x ] && [ "${VKVM_JAPANESE_FONT_TEXT_FILE:-}" != "$archive_text" ]; then
        echo "Japanese font text coverage mismatch; rebuild the stack with the requested text file" >&2
        exit 1
    fi
    VKVM_JAPANESE_FONT_SET="$archive_set"
    VKVM_JAPANESE_FONT_TEXT_FILE="$archive_text"
    VKVM_FONT_SIGNATURE="$archive_signature"
    # A matching pathname is insufficient: the text file or source data may have
    # changed after the stack archive was built. Recreate the selected pack and
    # compare its content signature whenever the firmware caller supplied a font
    # selector, so a stale archive cannot be labelled as the requested build.
    if [ "$explicit_font_request" -eq 1 ] && [ -n "$archive_profile" ]; then
        vkvm_prepare_japanese_font "$HERE" "rp2350"
        if [ "$VKVM_FONT_SIGNATURE" != "$archive_signature" ]; then
            echo "Japanese font content signature mismatch; rebuild the stack for the current sources" >&2
            echo "  archive: $archive_signature" >&2
            echo "  current: $VKVM_FONT_SIGNATURE" >&2
            exit 1
        fi
        VKVM_FONT_SIGNATURE="$archive_signature"
    fi
else
    VKVM_FONT_SIGNATURE=legacy
fi

BUILD="$HERE/build/rp2350-${VKVM_BOARD:-pico2}"
mkdir -p "$BUILD"
cd "$BUILD"
#
# Which board; see targets/rp2350/boards/README.md.
#
# pico2 is the default because it is what the release ships and what the documented
# procedure is written against (#63, #64). It is also the most available board, has 4 MB
# rather than 2, and defines soft keys -- so VKVM_BOOT_MODE=ams works on it, which the
# 2 MB rp2350-usb-a cannot do at all.
#
# rp2350-usb-a is still supported and still verified; it is no longer what you get by
# typing nothing.
#
BOARD="${VKVM_BOARD:-pico2}"
CMAKE_ARGS=(-DCMAKE_BUILD_TYPE=Release -DVKVM_BOARD="$BOARD")
# Only pass the panel when asked. Left alone, the board file's default applies; passing it
# unconditionally would make every board look like it had the same display.
if [ -n "${VKVM_PANEL:-}" ]; then
    CMAKE_ARGS+=(-DVKVM_PANEL="$VKVM_PANEL")
fi
# Same rule for the boot mode: unset means the target's default (midlet). Note that
# scripts/make-rp2350-image.sh reads VKVM_BOOT_MODE too and has to be given the same value
# -- the firmware and the filesystem it expects are chosen together.
if [ -n "${VKVM_BOOT_MODE:-}" ]; then
    CMAKE_ARGS+=(-DVKVM_BOOT_MODE="$VKVM_BOOT_MODE")
fi
if [ -n "${VKVM_PIN_WALK:-}" ]; then
    CMAKE_ARGS+=(-DVKVM_PIN_WALK=ON)
fi
# The way out if the display misbehaves after the overlapped transfer. See panel.c.
if [ "${VKVM_PANEL_STAGE:-1}" = "0" ]; then
    CMAKE_ARGS+=(-DVKVM_PANEL_STAGE=OFF)
fi
if [ -n "${VKVM_PANEL_FLIP:-}" ]; then
    CMAKE_ARGS+=(-DVKVM_PANEL_FLIP=ON)
fi
if [ -n "${VKVM_SCREEN:-}" ]; then
    CMAKE_ARGS+=(-DVKVM_SCREEN="$VKVM_SCREEN")
fi
if [ -n "${VKVM_HEAP_IN_PSRAM:-}" ]; then
    CMAKE_ARGS+=(-DVKVM_HEAP_IN_PSRAM=ON)
fi
# Always write this cache value: switching from a Japanese build back to legacy must clear
# the previous profile instead of silently reusing it from CMakeCache.txt.
CMAKE_ARGS+=(-DVKVM_JAPANESE_FONT_PROFILE="${VKVM_JAPANESE_FONT_PROFILE:-}")
#
# EVERY BUILD OPTION GOES THROUGH THIS LIST, AND FORGETTING ONE IS SILENT.
#
# An option missing here does not fail -- the build succeeds with the board's default and
# reports on a configuration nobody asked for. That happened three times in one day:
# VKVM_PANEL_BAUD, VKVM_HEAP_KB, and VKVM_AUDIO. Adding an option to the CMakeLists is
# therefore only half of adding an option.
#
for v in VKVM_HEAP_KB VKVM_POOL_KB VKVM_PSRAM_DIV VKVM_BL_LEVEL \
         VKVM_FS_OFFSET_KB VKVM_FS_KB VKVM_AUDIO VKVM_AUDIO_TONE_HZ \
         VKVM_I2S_SLOT_BITS VKVM_I2S_BLOCK_FRAMES VKVM_PANEL_BAUD \
         VKVM_PANEL_W VKVM_PANEL_H VKVM_PANEL_COL_OFFSET VKVM_PANEL_ROW_OFFSET \
         VKVM_PANEL_SETTLE_MS VKVM_PANEL_SLPOUT_MS VKVM_PANEL_WARMUP_MS \
         VKVM_PANEL_TRACE_FRAMES VKVM_SYNTH MSS_DIR VKVM_MSS_PROFILE VKVM_MSS_RAM VKVM_SYNTH_VOICES \
         VKVM_SYNTH_ARENA_BYTES VKVM_AUDIO_LEVEL_PERCENT; do
    eval "val=\${$v:-}"
    if [ -n "$val" ]; then
        CMAKE_ARGS+=(-D$v="$val")
    fi
done
cmake "${CMAKE_ARGS[@]}" "$HERE/targets/rp2350" > /dev/null
cmake --build . -j"$(nproc)" > /dev/null
{
    printf 'profile=%s\n' "${VKVM_JAPANESE_FONT_PROFILE:-}"
    printf 'set=%s\n' "${VKVM_JAPANESE_FONT_SET:-legacy}"
    printf 'text=%s\n' "${VKVM_JAPANESE_FONT_TEXT_FILE:-}"
    printf 'signature=%s\n' "${VKVM_FONT_SIGNATURE:-legacy}"
} > "$BUILD/japanese-font-build.env"

#
# THE PROGRAM ON ITS OWN, AND THE NAME SAYS SO.
#
# It used to be copied out as out/micromidp.uf2, which looks exactly like something to
# flash and is not: it contains no filesystem, so a board given it comes up, mounts an
# empty volume and halts on a missing jwc_properties.ini. The complete image is what
# scripts/make-rp2350-image.sh writes, as out/micromidp-<board>.uf2.
#
# That is not a hypothetical. Two images were handed over under names implying they were
# whole -- pico2-midlet and pico2-ams -- and both were this file renamed. The board's
# diagnostics were perfect and said the filesystem was empty; the mistake was upstream of
# anything the firmware could see, in which file got picked up.
#
# So it is named for what it is. It remains useful on its own for VKVM_PIN_WALK, which
# never reaches the filesystem.
#
mkdir -p "$HERE/out"
PROGRAM_ONLY="$HERE/out/micromidp-$BOARD-program-only.uf2"
cp micromidp.uf2 "$PROGRAM_ONLY"
echo
arm-none-eabi-size micromidp.elf
ls -l "$PROGRAM_ONLY"
echo
echo "THIS IS THE PROGRAM ONLY -- no filesystem, so a board given it halts on a missing"
echo "jwc_properties.ini. Run scripts/make-rp2350-image.sh to get the image to flash."
