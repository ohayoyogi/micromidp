#!/usr/bin/env bash
#
# Build the phoneME stack for the ESP32-S3.
#
# WHY THIS TARGET IS DIFFERENT FROM THE VITA, AND WHY IT IS THE SAME
#
# The same, because the CLDC build here is `arch = c` -- the C interpreter, no generated
# assembly, no compiler. That configuration has nothing architecture-specific in it, which
# is why the Vita build was possible without touching the VM, and it is why an Xtensa one
# is the same three lines of configuration rather than a port.
#
# Different, because of memory. On a Vita the whole stack is a rounding error against
# 256MB. Here there are 512KB of internal SRAM and 8MB of PSRAM, and the question the
# earlier miniJVM spike (mcu/esp32s3, B-24) was built to answer -- does 7MB of class
# metadata fit -- does not apply to this stack at all: phoneME romizes, so the classes are
# a const image in flash and the RAM cost is the Java heap plus the VM's own state.
#
# WHAT THIS SCRIPT DOES AND DOES NOT PROVE
#
# It builds. Whether it runs is a question for hardware, which is not in this environment.
# Every number this file mentions is either measured elsewhere or labelled as an estimate.
#
# The stages match scripts/66; read that one first, the differences are noted inline.
set -euo pipefail

# Derived from this script, not baked in: a clone lands wherever the user put it.
ROOT="${MICROMIDP_ROOT:-$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)}"

#
# Which board. Flash size, PSRAM mode and the partition table all differ, so each board
# brings its own sdkconfig overlay and partition table beside its pin header.
#
BOARD="${VKVM_BOARD:-${1:-esp32s3-zero}}"

JAPANESE_DEFS=""
. "$ROOT/scripts/lib/japanese-font.sh"
vkvm_prepare_japanese_font "$ROOT" "esp32s3-$BOARD"
FONT_SET="${VKVM_FONT_SET:-legacy}"
FONT_TEXT_FILE="${VKVM_JAPANESE_FONT_TEXT_FILE:-}"
if [ -n "$VKVM_FONT_PROFILE" ]; then
    FONT_ID=2; [ "$VKVM_FONT_PROFILE" = compact ] && FONT_ID=1; [ "$VKVM_FONT_PROFILE" = roomy ] && FONT_ID=3
    FONT_REL_DIR="${VKVM_FONT_GENERATED_DIR#$ROOT/}"
    JAPANESE_DEFS="-DVKVM_JAPANESE_FONT_PROFILE=\\\"${VKVM_FONT_PROFILE}\\\" -I/work/$FONT_REL_DIR -DVKVM_JAPANESE_FONT_HEADER=\\\"${VKVM_FONT_HEADER}\\\" -DVKVM_JAPANESE_FONT_PROFILE_ID=${FONT_ID}"
fi

#
# The board may be given either way, because being given it and ignoring it is worse than
# not accepting it at all. This script was called as
#
#     scripts/build-phoneme-esp32s3.sh esp32s3-nano
#
# repeatedly, and quietly built esp32s3-zero every time -- a different partition table, a
# different flash size, and midlet boot instead of ams. Everything succeeded and the image
# was for another board.
#
if [ -n "${1:-}" ] && [ ! -f "$ROOT/targets/esp32s3/boards/$1.h" ]; then
    echo "unknown board '$1'; have:" >&2
    ls "$ROOT/targets/esp32s3/boards/"*.h | xargs -n1 basename | sed 's/\.h$//;s/^/  /' >&2
    exit 1
fi
if [ ! -f "$ROOT/targets/esp32s3/boards/$BOARD.h" ]; then
    echo "unknown board '$BOARD'. Available:" >&2
    ls "$ROOT/targets/esp32s3/boards/"*.h 2>/dev/null | xargs -n1 basename | sed 's/\.h$//;s/^/  /' >&2
    exit 1
fi
BOOT="${VKVM_BOOT_MODE:-midlet}"
case "$BOOT" in
    midlet|ams) ;;
    *) echo "VKVM_BOOT_MODE must be 'midlet' or 'ams', not '$BOOT'" >&2; exit 1 ;;
esac
USE_KDDIP="${USE_KDDIP:-false}"
case "$USE_KDDIP" in
    true|false) ;;
    *) echo "USE_KDDIP must be true or false" >&2; exit 1 ;;
esac
KJX_CONTENT="${VKVM_MIDLET:-}"
if [[ "${KJX_CONTENT,,}" == *.kjx ]]; then
    if [ "$USE_KDDIP" != true ]; then
        echo "KJX needs USE_KDDIP=true" >&2
        exit 1
    fi
    if [[ "$KJX_CONTENT" != /* && ! -f "$KJX_CONTENT" && -f "$ROOT/out/$KJX_CONTENT" ]]; then
        KJX_CONTENT="$ROOT/out/$KJX_CONTENT"
    fi
    python3 "$ROOT/tools/kjx.py" info "$KJX_CONTENT" >/dev/null
else
    KJX_CONTENT=
fi
SCREEN="${VKVM_SCREEN:-}"
# Reinstall over an existing store. See list_storage() in main.c for when this is wanted.
#
# EVERY BOOLEAN IS PASSED EVERY TIME, ON OR OFF.
#
# CMake cache variables persist. Leaving one out does not clear it -- it keeps whatever the
# last build set -- so an image built "without" a diagnostic silently kept it. That has
# happened twice: a 5ms panel delay and a disabled audio task, both of which then went to
# hardware wearing the wrong label. Writing the value explicitly costs nothing and makes
# the command line the whole truth.
#
FORCE=""
FORCE="$FORCE -DVKVM_FORCE_INSTALL=$(if [ -n "${VKVM_FORCE_INSTALL:-}" ]; then echo ON; else echo OFF; fi)"
if [ -n "${VKVM_PANEL:-}" ]; then
    FORCE="$FORCE -DVKVM_PANEL=$VKVM_PANEL"
fi
# The boot tone, for checking an amplifier before there is a synthesiser. Passed through
# like the panel above; the CMake option existed without this and so could not be reached
# from the entry point, which is how the first tone image came out silent.
if [ -n "${VKVM_AUDIO_TONE:-}" ]; then
    FORCE="$FORCE -DVKVM_AUDIO_TONE=$VKVM_AUDIO_TONE"
fi
FORCE="$FORCE -DVKVM_AUDIO_SELFTEST=$(if [ -n "${VKVM_AUDIO_SELFTEST:-}" ]; then echo ON; else echo OFF; fi)"
if [ -n "${VKVM_AUDIO_RATE:-}" ]; then
    FORCE="$FORCE -DVKVM_AUDIO_RATE=$VKVM_AUDIO_RATE"
fi
if [ -n "${VKVM_PANEL_MHZ:-}" ]; then
    FORCE="$FORCE -DVKVM_PANEL_MHZ=$VKVM_PANEL_MHZ"
fi
echo "board: $BOARD, boot: $BOOT${SCREEN:+, screen: $SCREEN}${VKVM_PANEL:+, panel $VKVM_PANEL}${VKVM_AUDIO_TONE:+, tone ${VKVM_AUDIO_TONE}Hz}${VKVM_AUDIO_SELFTEST:+, synth self-test}${VKVM_PANEL_MHZ:+, SPI ${VKVM_PANEL_MHZ}MHz}"

#
# The rest of the panel options, AFTER the echo, not before it.
# Two unrelated branches appending to the same gap is a merge conflict for no reason, and
# every gap above belongs to something else -- the audio options take one, and the echo
# line itself is edited by them, which makes even the line before it contested. FORCE is
# not read until idf.py runs, so down here is as good as up there.
#
# VKVM_MSS_PROFILE is a file name that CMake and the container resolve from other directories.
if [ -n "${VKVM_MSS_PROFILE:-}" ]; then
    [ -f "$VKVM_MSS_PROFILE" ] || { echo "VKVM_MSS_PROFILE: no such file: $VKVM_MSS_PROFILE" >&2; exit 1; }
    VKVM_MSS_PROFILE="$(cd "$(dirname "$VKVM_MSS_PROFILE")" && pwd -P)/$(basename "$VKVM_MSS_PROFILE")"
fi
for v in VKVM_PANEL_TRACE_FRAMES VKVM_PANEL_SETTLE_MS VKVM_PANEL_SLPOUT_MS VKVM_PANEL_TEST_MS VKVM_PANEL_WINDOW_GAP_US VKVM_PANEL_GAP_FRAMES \
         VKVM_SYNTH MSS_DIR VKVM_MSS_PROFILE VKVM_SYNTH_VOICES VKVM_SYNTH_ARENA_BYTES VKVM_AUDIO_LEVEL_PERCENT; do
    eval "val=\${$v:-}"
    if [ -n "$val" ]; then
        FORCE="$FORCE -D$v=$val"
    fi
done
if [ -n "${VKVM_PANEL_WARMUP_MS:-}" ]; then
    FORCE="$FORCE -DVKVM_PANEL_WARMUP_MS=$VKVM_PANEL_WARMUP_MS"
fi
FORCE="$FORCE -DVKVM_DISABLE_AUDIO=$(if [ -n "${VKVM_DISABLE_AUDIO:-}" ]; then echo ON; else echo OFF; fi)"
FORCE="$FORCE -DVKVM_PANEL_TEST=$(if [ -n "${VKVM_PANEL_TEST:-}" ]; then echo ON; else echo OFF; fi)"
# The glass, when it is smaller than the controller's 240x320. See the CMake option.
for v in VKVM_PANEL_W VKVM_PANEL_H VKVM_PANEL_COL_OFFSET VKVM_PANEL_ROW_OFFSET; do
    eval "val=\${$v:-}"
    if [ -n "$val" ]; then
        FORCE="$FORCE -D$v=$val"
    fi
done

#
# Which source this image is built from, spelled the way the RP2350 build spells it
# (targets/rp2350/CMakeLists.txt): the short hash, and -dirty for edited sources.
#
# Worked out here rather than in CMake because CMake runs inside the container, and in a
# git worktree -- which is how scripts/package-release.sh builds -- the repository's
# metadata lives outside the mount, so git in there cannot answer. It is a -D option, so
# it is left out of the target signature below: a new commit rebuilds main.c, not the lot.
#
BUILD_REV=$(git -C "$ROOT" rev-parse --short HEAD 2>/dev/null || echo unknown)
if [ "$BUILD_REV" != unknown ] && [ -n "$(git -C "$ROOT" status --porcelain 2>/dev/null)" ]; then
    BUILD_REV="$BUILD_REV-dirty"
fi
FORCE="$FORCE -DVKVM_BUILD_REV=$BUILD_REV"
# Always write this cache value: switching back to legacy must clear a prior profile.
FORCE="$FORCE -DVKVM_JAPANESE_FONT_PROFILE=${VKVM_FONT_PROFILE:-}"

#
# WHEN THE ESP-IDF TARGET HAS TO BE SET AGAIN, AND WHEN IT MUST NOT BE.
#
# sdkconfig is generated from the defaults ONLY when it does not exist, so one left over
# from a different board silently wins and the build comes out for the previous one --
# with that board's flash size, which is the setting that quietly writes past the end of a
# smaller part. Deleting it unconditionally cured that.
#
# IT ALSO MADE EVERY BUILD A FULL REBUILD. `idf.py set-target` clears the build directory,
# so ~980 objects were recompiled to change one line of panel.c, and an edit-and-look
# round trip cost ten minutes. That is not a small tax on a bug that is being bisected on
# hardware.
#
# So the wipe now happens when the thing it protects against has actually changed: the
# board, the boot mode, the screen, or either defaults file. Anything else -- the -D
# options for panel timing and the like -- is a CMake cache variable, which reconfigures
# and rebuilds only what depends on it.
#
IDF_DIR="$ROOT/targets/esp32s3"
IDF_STAMP="$IDF_DIR/build/.vkvm-idf-target"
idf_sig="$BOARD|$BOOT|$SCREEN|$(cat "$IDF_DIR/sdkconfig.defaults" \
    "$IDF_DIR/boards/$BOARD.sdkconfig" 2>/dev/null | md5sum | cut -c1-32)"

if [ -f "$IDF_DIR/sdkconfig" ] && [ -f "$IDF_STAMP" ] &&
   [ "$(cat "$IDF_STAMP")" = "$idf_sig" ]; then
    NEED_SET_TARGET=0
    echo "idf: target already set for this configuration; building incrementally"
else
    NEED_SET_TARGET=1
    # if/then, not [ ] && echo: under `set -e` a false test would end the script here.
    if [ -f "$IDF_STAMP" ]; then
        echo "idf: configuration changed -- was $(cat "$IDF_STAMP")"
    fi
    echo "idf: setting target (this clears the build directory)"
    rm -f "$IDF_DIR/sdkconfig"
fi
JDK8="${JDK8:-/usr/lib/jvm/adoptopenjdk-8-hotspot-arm64}"
# The container gets this directory at the same path, whatever it is. It used to get
# /usr/lib/jvm, which is where the JDK lives on one machine; on a CI runner it is under
# /opt/hostedtoolcache and the container reported javac "not found".
JDK8=$(cd "$JDK8" && pwd -P)
PM="$ROOT"
IMAGE="${IDF_IMAGE:-espressif/idf:release-v5.3}"

CLDC_BUILD="${CLDC_BUILD:-/tmp/build-cldc-esp32s3}"
MIDP_BUILD="${MIDP_BUILD:-/tmp/build-midp-esp32s3}"

# The generators run on the host as armhf binaries -- 32-bit, little-endian, the same word
# size and byte order as Xtensa, so romgen's output is directly usable. A 64-bit romgen
# would need phoneME's CROSS_GENERATOR path; this side-steps it, exactly as the Vita build
# does. See docs/BUILDING.md.
. "$ROOT/scripts/lib/build-guard.sh"
vkvm_reexec_deterministic "$0" "$@"
vkvm_docker_deterministic_init "$IMAGE"
#
# Rebuild from scratch when the flags change: make does not track them, and a
# library with objects compiled two ways links and then behaves differently every
# run. See scripts/lib/build-guard.sh.
#
#
# "jsr135=on" is part of the signature because MIDP's Java file list is GENERATED ONCE.
# Turning USE_JSR_135 on in an existing build directory leaves the old list in place, so
# the new Configuration.jpp is compiled against a class list that does not contain
# ImageAccess -- and the error is "cannot find symbol" in a generated file, which reads as
# a broken source tree rather than a stale one. Fourth instance of the pattern in
# scripts/lib/build-guard.sh.
#
ESP_CXXFLAGS="${VKVM_EXTRA_CXXFLAGS:--Wno-error=narrowing}"
vkvm_flag_guard "$PM/build-javacall-esp32s3" "esp32s3 xtensa-esp32s3-elf- -mlongcalls jsr135=on font=$VKVM_FONT_SIGNATURE cxx=$ESP_CXXFLAGS"
vkvm_flag_guard "$PM/build-pcsl-esp32s3" "esp32s3 xtensa-esp32s3-elf- -mlongcalls jsr135=on font=$VKVM_FONT_SIGNATURE cxx=$ESP_CXXFLAGS"
vkvm_flag_guard "$CLDC_BUILD" "esp32s3 xtensa-esp32s3-elf- -mlongcalls jsr135=on font=$VKVM_FONT_SIGNATURE cxx=$ESP_CXXFLAGS"
vkvm_flag_guard "$MIDP_BUILD" "esp32s3 xtensa-esp32s3-elf- -mlongcalls jsr135=on font=$VKVM_FONT_SIGNATURE cxx=$ESP_CXXFLAGS kddip=$USE_KDDIP"

#
# The CLDC generators are 32-bit host programs, and parts of the target build run them
# inside the container. On an aarch64 host they are armhf (arm-linux-gnueabihf-); on an
# x86-64 host they are i386, built with -m32 (gcc-multilib), which javacall_esp32s3.cfg
# selects the way javacall_rp2350.cfg does. Either way the container needs the host's
# 32-bit runtime, so it is mounted in. HOST_GCC_PREFIX overrides the choice, as it does
# for scripts/build-phoneme-rp2350.sh.
#
case "$(uname -m)" in
    x86_64|i[3-6]86)
        HOST_GCC_PREFIX="${HOST_GCC_PREFIX-}"
        HOST_ROMGEN_ARCH=()
        ARMHF_MOUNTS=(
            -v /usr/lib32:/usr/lib32:ro
            -v /lib/ld-linux.so.2:/lib/ld-linux.so.2:ro
        )
        ;;
    *)
        HOST_GCC_PREFIX="${HOST_GCC_PREFIX-arm-linux-gnueabihf-}"
        HOST_ROMGEN_ARCH=(target_arch=aarch64)
        ARMHF_MOUNTS=(
            -v /usr/arm-linux-gnueabihf:/usr/arm-linux-gnueabihf:ro
            -v /usr/lib/arm-linux-gnueabihf:/usr/lib/arm-linux-gnueabihf:ro
            -v /lib/ld-linux-armhf.so.3:/lib/ld-linux-armhf.so.3:ro
        )
        ;;
esac

# VKVM_SYNTH=mss compiles micro-smaf-synth from MSS_DIR into the application, so the
# container has to see it. It is read-only: nothing is written there.
MSS_MOUNT=()
if [ "${VKVM_SYNTH:-}" = "mss" ]; then
    MSS_DIR="${MSS_DIR:?VKVM_SYNTH=mss needs MSS_DIR, a micro-smaf-synth checkout}"
    MSS_DIR="$(cd "$MSS_DIR" && pwd -P)"
    MSS_MOUNT=(-v "$MSS_DIR:$MSS_DIR:ro")
    # VKVM_MSS_PROFILE=<file.mspf> embeds that file as the voice data (made absolute above); the
    # container sees it read-only at the same path, like MSS_DIR.
    if [ -n "${VKVM_MSS_PROFILE:-}" ]; then
        MSS_MOUNT+=(-v "$VKVM_MSS_PROFILE:$VKVM_MSS_PROFILE:ro")
    fi
fi

esp() {
    mkdir -p "$CLDC_BUILD" "$MIDP_BUILD"
    docker run --rm "${VKVM_DOCKER_ASLR_FLAGS[@]}" \
        -v "$ROOT:/work" \
        -v "$CLDC_BUILD:$CLDC_BUILD" -v "$MIDP_BUILD:$MIDP_BUILD" \
        -v "$JDK8:$JDK8:ro" \
        "${ARMHF_MOUNTS[@]}" "${MSS_MOUNT[@]}" \
        -u "$(id -u):$(id -g)" -e HOME=/tmp \
        -e JDK_DIR="$JDK8" \
        -e JVMWorkSpace=/work/cldc -e JVMBuildSpace="$CLDC_BUILD" \
        -e PCSL_OUTPUT_DIR=/work/build-pcsl-esp32s3 \
        -e JAVACALL_OUTPUT_DIR=/work/build-javacall-esp32s3 \
        -e JAVACALL_DIR=/work/javacall \
        -e MICROMIDP_JAVACALL_DIR=/work/javacall \
        -e TOOLS_DIR=/work/tools \
        -e JVM_DIR=/work/cldc \
        -e CLDC_DIST_DIR="$CLDC_BUILD/javacall_esp32s3/dist" \
        -e MIDP_OUTPUT_DIR="$MIDP_BUILD" \
        -e AR=xtensa-esp32s3-elf-ar -e RANLIB=xtensa-esp32s3-elf-ranlib \
        -w "$1" "$IMAGE" ${VKVM_DOCKER_ASLR_PREFIX}bash -c '. $IDF_PATH/export.sh >/dev/null 2>&1
            export PATH=$JDK_DIR/bin:/tmp/bin:$PATH
            mkdir -p /tmp/bin
            cp /work/scripts/mergelib /tmp/bin/mergelib && chmod +x /tmp/bin/mergelib
            '"$2"
}

echo "=== 1/4 javacall (esp32s3) ==="
esp /work/javacall/configuration/esp32s3 \
    "make GNU_TOOLS_BINDIR=xtensa-esp32s3-elf- SUBSYSTEM_EVENTS_MODULES=slave_mode VKVM_EXTRA_DEFS='$JAPANESE_DEFS'"

echo
echo "=== 2/4 pcsl (esp32s3) ==="
esp /work/pcsl \
    "make PCSL_PLATFORM=javacall_xtensa_gcc GNU_TOOLS_BINDIR=xtensa-esp32s3-elf- \
          NETWORK_MODULE=javacall FILE_MODULE=javacall"
ln -sfn javacall_xtensa "$PM/build-pcsl-esp32s3/javacall_c" 2>/dev/null || true

#
# THE HOST PREVERIFIER HAS TO BE IN THE TREE BEFORE romgen, NOT AFTER IT.
#
# Same as scripts/build-phoneme-rp2350.sh, and for the same reason: CLDC's _loopgen wants a
# preverifier built for the MACHINE DOING THE BUILDING, from inside the source tree at
# build/share/bin/<host_os>_<host_arch>/. phoneME ships that binary for i386, arm and sparc
# and for nothing since, so on any other host romgen stops with
#
#     No rule to make target '.../cldc/build/share/bin/linux_<arch>/preverify'
#
# The copy further down fills in the dist directory, which is a different file for a
# different consumer and happens too late to help here.
#
HOST_ARCH=$(case "$(uname -m)" in
            i[3-6]86|i86pc) echo i386 ;;
            sparc*|sun4u)   echo sparc ;;
            *)              uname -m ;;
            esac)
HOST_BIN="$PM/cldc/build/share/bin/linux_$HOST_ARCH"
if [ ! -x "$HOST_BIN/preverify" ]; then
    echo "=== host preverifier for linux_$HOST_ARCH ==="
    mkdir -p "$HOST_BIN"
    cp "$("$ROOT/scripts/build-host-preverifier.sh")" "$HOST_BIN/preverify"
fi

echo
echo "=== 3/4 CLDC: host generators, then the Xtensa target ==="
( cd "$PM/cldc/build/javacall_esp32s3" && \
  JVMWorkSpace="$PM/cldc" JVMBuildSpace="$CLDC_BUILD" \
  PCSL_OUTPUT_DIR="$PM/build-pcsl-esp32s3" \
  JAVACALL_OUTPUT_DIR="$PM/build-javacall-esp32s3" JDK_DIR="$JDK8" \
  make romgen ENABLE_PCSL=true NO_STATIC_LINK=true "${HOST_ROMGEN_ARCH[@]}" \
       GCC_PREFIX="$HOST_GCC_PREFIX" >/dev/null )

mkdir -p "$CLDC_BUILD/javacall_esp32s3/dist/bin" "$CLDC_BUILD/javacall_esp32s3/dist/lib"
cp "$("$ROOT/scripts/build-host-preverifier.sh")" \
   "$CLDC_BUILD/javacall_esp32s3/dist/bin/preverify"

# The standalone VM executable cannot be linked here and does not need to be.
#
# -k, so that its failure does not also cancel the dist step that comes after it in the
# same rule. Without it the archives and jvmconfig.h never reach dist/ and MIDP reports
# "CLDC_DIST_DIR points to invalid directory", which sounds like a path mistake.
#
# It wants ftruncate and nanosleep, which on this target come from ESP-IDF's components at
# application link time, not from the bare toolchain. The failure is expected -- but it
# also stops the build's own dist step, which is what the next stage reads, so the archives
# are copied across by hand and their presence is the real check.
esp /work/cldc/build/javacall_esp32s3 \
    "make -k _product ENABLE_PCSL=true NO_STATIC_LINK=true GCC_PREFIX=xtensa-esp32s3-elf- || true"

TARGET_BIN="$CLDC_BUILD/javacall_esp32s3/target/bin"
if [ ! -f "$TARGET_BIN/libcldc_vm.a" ]; then
    echo "CLDC did not produce libcldc_vm.a" >&2
    exit 1
fi
cp "$TARGET_BIN"/libcldc_vm*.a "$CLDC_BUILD/javacall_esp32s3/dist/lib/"

# The two headers the dist step had not reached yet. MIDP's Verify.gmk reads jvmconfig.h to
# check that the VM was configured the way MIDP expects (Monet, verify-once, profiles), so
# a missing one is reported as "CLDC_DIST_DIR points to invalid directory" -- which sounds
# like a path mistake and is not one.
cp "$CLDC_BUILD/javacall_esp32s3/target/generated/jvmconfig.h" \
   "$CLDC_BUILD/javacall_esp32s3/dist/include/"
#
# kni_md.h from cpu/c, named rather than searched for.
#
# `find -name kni_md.h -exec cp` copied all four the VM ships -- arm, thumb2, i386, c --
# one over another, and whichever landed last won. The i386 one did, and it decides jlong
# with `#ifndef LINUX`, so anything including it without -DLINUX gets `__int64` and a
# compiler that has never heard of it. MIDP's own build does define LINUX, so this only
# surfaced when the application first included a MIDP header.
#
# This build is arch = c. That is the one to take.
cp "$PM/cldc/src/vm/cpu/c/kni_md.h" "$CLDC_BUILD/javacall_esp32s3/dist/include/"
echo "CLDC: $(ls -l "$TARGET_BIN/libcldc_vm.a" | awk '{print $5}') bytes"

echo
echo "=== 4/4 MIDP (esp32s3) ==="
# TARGET_CPU only names an output directory here; the interpreter is the C one, so there is
# no architecture in the build beyond the toolchain prefix.
esp /work/midp/build/javacall \
    "make JAVACALL_PLATFORM=linux_arm_gcc TARGET_CPU=xtensa HOST_CPU=arm USE_JSR_293=false \
          USE_JSR_135=true JSR_135_DIR=/work/jsr135 \
          USE_KDDIP=$USE_KDDIP KDDIP_DIR=/work/profiles/kddi \
          ABSTRACTIONS_DIR=/work/abstractions \
          SUBSYSTEM_EVENTS_MODULES=slave_mode USE_DYNAMIC_PERMISSIONS=false \
          GNU_TOOLS_BINDIR=xtensa-esp32s3-elf- \
          EXTRA_CPPFLAGS='$JAPANESE_DEFS $ESP_CXXFLAGS' || true"

if [ ! -f "$MIDP_BUILD/bin/xtensa/libjvm.a" ]; then
    echo "MIDP did not produce libjvm.a for xtensa" >&2
    exit 1
fi

echo
ls -l "$MIDP_BUILD/bin/xtensa/libjvm.a"

echo
echo "=== 5/5 ESP-IDF application ==="
# The storage partition's contents come from the MIDP build, not from the repository: lib/
# is 636KB of skin images and the property file, and a stale copy of it is the kind of
# thing that fails at runtime with a message about something else.
rm -rf "$ROOT/targets/esp32s3/storage/lib"
mkdir -p "$ROOT/targets/esp32s3/storage/lib"
cp -r "$MIDP_BUILD"/lib/* "$ROOT/targets/esp32s3/storage/lib/"
cp "$MIDP_BUILD/bin/xtensa/jwc_properties.ini" "$ROOT/targets/esp32s3/storage/lib/"

#
# The MIDlets, copied every time rather than only when absent.
#
# "Only when absent" shipped a stale jar: the file survived a rebuild of the thing that
# produced it, and the image went out with a MIDlet nobody had built.
#
#
# VKVM_STOP_AFTER_STACK=1 stops here, with the libraries built and no application.
# scripts/build-content.sh needs this stack's class libraries and this script's last step
# needs the content, so a clean build from nothing runs this, then the content, then this
# again (which is incremental up to here).
#
if [ -n "${VKVM_STOP_AFTER_STACK:-}" ]; then
    echo "stack built; stopping before the application (VKVM_STOP_AFTER_STACK)"
    exit 0
fi

STAGE="$ROOT/targets/esp32s3/storage"
if [ -z "$KJX_CONTENT" ] && [ ! -f "$ROOT/out/apps.txt" ]; then
    echo "no content -- run scripts/build-content.sh first" >&2
    exit 1
fi
rm -f "$STAGE"/*.jar "$STAGE"/*.kjx "$STAGE/apps.txt"
if [ -n "$KJX_CONTENT" ]; then
    cp "$KJX_CONTENT" "$STAGE/app.kjx"
    printf '%s\n' app.kjx > "$STAGE/apps.txt"
else
    cp "$ROOT/out/apps.txt" "$STAGE/apps.txt"
    while read -r jar; do
        [ -n "$jar" ] || continue
        cp "$ROOT/out/$jar" "$STAGE/$jar"
        echo "embedding $jar ($(stat -c%s "$ROOT/out/$jar") bytes)"
    done < "$ROOT/out/apps.txt"
fi

#
# In midlet mode the board installs one jar under a fixed name. Which one is a choice, not
# whatever sorted first -- VKVM_MIDLET=starraid.jar. In AMS mode every jar is installed
# and app.jar is not used at all.
#
if [ "$BOOT" = "midlet" ] && [ -z "$KJX_CONTENT" ]; then
    ONE="${VKVM_MIDLET:-$(head -1 "$ROOT/out/apps.txt")}"
    if [ ! -f "$ROOT/out/$ONE" ]; then
        echo "VKVM_MIDLET=$ONE is not in out/. Available:" >&2
        sed 's/^/  /' "$ROOT/out/apps.txt" >&2
        exit 1
    fi
    cp "$ROOT/out/$ONE" "$STAGE/app.jar"
    echo "midlet mode: app.jar is $ONE"
fi

#
# The application manager's own resources, and the .jad that keeps it off its splash
# screen. Both only matter in AMS mode; copying them always costs 25KB and means a
# rebuild between modes does not have to remember.
#
rm -rf "$STAGE/appdb"
mkdir -p "$STAGE/appdb"
cp "$MIDP_BUILD"/appdb/*.png "$MIDP_BUILD"/appdb/_main.ks "$STAGE/appdb/" 2>/dev/null || true
cat > "$STAGE/lib/manager.jad" <<'JAD'
MIDlet-Name: micromidp Manager
MIDlet-Version: 1.0.0
MIDlet-Vendor: micromidp
MicroEdition-Profile: MIDP-2.0
MicroEdition-Configuration: CLDC-1.1
logo-displayed: 1
JAD

SET_TARGET=""
if [ "$NEED_SET_TARGET" = 1 ]; then
    SET_TARGET="idf.py -DSDKCONFIG_DEFAULTS='sdkconfig.defaults;boards/$BOARD.sdkconfig' \
                    -DVKVM_BOARD=$BOARD -DVKVM_BOOT_MODE=$BOOT -DVKVM_SCREEN=$SCREEN $FORCE \
                    set-target esp32s3 >/dev/null &&"
fi

docker run --rm "${VKVM_DOCKER_ASLR_FLAGS[@]}" -v "$ROOT:/work" -u "$(id -u):$(id -g)" -e HOME=/tmp \
    -e MIDP_BUILD="$MIDP_BUILD" \
    -e JAVACALL_OUT=/work/build-javacall-esp32s3 \
    -e PCSL_OUT=/work/build-pcsl-esp32s3 \
    -e CLDC_DIST_DIR="$CLDC_BUILD/javacall_esp32s3/dist" \
    -v "$CLDC_BUILD:$CLDC_BUILD" \
    -v "$MIDP_BUILD:$MIDP_BUILD" "${MSS_MOUNT[@]}" \
    -w /work/targets/esp32s3 "$IMAGE" \
    ${VKVM_DOCKER_ASLR_PREFIX}bash -c ". \$IDF_PATH/export.sh >/dev/null 2>&1 && \
             $SET_TARGET \
             idf.py -DSDKCONFIG_DEFAULTS='sdkconfig.defaults;boards/$BOARD.sdkconfig' \
                    -DVKVM_BOARD=$BOARD -DVKVM_BOOT_MODE=$BOOT -DVKVM_SCREEN=$SCREEN $FORCE build"

{
    printf 'profile=%s\n' "$VKVM_FONT_PROFILE"
    printf 'set=%s\n' "${VKVM_FONT_SET:-legacy}"
    printf 'signature=%s\n' "$VKVM_FONT_SIGNATURE"
} > "$IDF_DIR/build/japanese-font-build.env"

# Only once the build has actually succeeded: a stamp written after a failed set-target
# would let the next run skip it and inherit the mess.
mkdir -p "$IDF_DIR/build"
printf '%s\n' "$idf_sig" > "$IDF_STAMP"

echo
echo "flash it with:"
echo "  cd targets/esp32s3 && idf.py -p /dev/ttyUSB0 flash monitor"
