#!/usr/bin/env bash
#
# Build the Windows/i386 stack from Linux with MinGW, for the libretro core.
#
# NOT build-phoneme-windows.sh. That one runs ON Windows, drives MSVC through Cygwin, and
# compiles upstream's phoneMEFeature/win32_x86 javacall -- the port runMidlet.exe uses.
# This one cross-compiles from Linux and uses THIS project's javacall/implementation, the
# same layer the MCU targets use. Both are wanted; see docs/PHONEME-CHANGES.md.
#
# WHY THE GENERATORS ARE BUILT TWICE OVER
#
# CLDC runs romgen during its own build. Cross-compiled to Windows it would be a .exe on a
# machine that cannot run one, so the generators are built with the HOST compiler and only
# the VM with MinGW. That is two make invocations rather than one, and it is the same
# split scripts/build-phoneme-esp32s3.sh uses for the same reason.
#
set -euo pipefail

ROOT="${MICROMIDP_ROOT:-$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)}"
ROOT=$(cd "$ROOT" && pwd)
PM="$ROOT"
USE_KDDIP="${USE_KDDIP:-false}"
variant=i386
if [ "$USE_KDDIP" = true ]; then
    variant=i386-kddip
fi
OUT="${WINDOWS_MINGW_BUILD_ROOT:-$ROOT/build/windows-mingw/$variant}"

#
# The posix-threads MinGW, not the win32-threads one.
#
# net_posix resolves host names on a pthread. The win32 flavour of this toolchain ships no
# pthread at all, and the failure arrives at the very last link -- after the whole stack
# has built -- as undefined references inside libjavacall.a.
#
CROSS_PREFIX="${CROSS_PREFIX:-i686-w64-mingw32-}"
command -v "${CROSS_PREFIX}gcc" >/dev/null || {
    echo "${CROSS_PREFIX}gcc not found. Install gcc-mingw-w64-i686-posix and g++-mingw-w64-i686-posix." >&2
    exit 1
}
command -v "${CROSS_PREFIX}g++" >/dev/null || {
    echo "${CROSS_PREFIX}g++ not found (CLDC is C++)." >&2
    exit 1
}
case "$("${CROSS_PREFIX}gcc" --version | head -1)" in
    *posix*) ;;
    *) echo "warning: ${CROSS_PREFIX}gcc is not the posix-threads build; the final link will fail on pthread_create." >&2 ;;
esac

JDK8="${JDK8:-${JAVA_HOME:-}}"
[ -x "${JDK8:-}/bin/javac" ] || { echo 'Set JDK8 to a JDK 8 installation.' >&2; exit 1; }
JDK8=$(cd "$JDK8" && pwd)
case "$("$JDK8/bin/javac" -version 2>&1)" in
    *" 1.8."*) ;;
    *) echo "JDK 8 is required; found $("$JDK8/bin/javac" -version 2>&1) at $JDK8" >&2; exit 1 ;;
esac

JAVACALL_OUTPUT_DIR="$OUT/javacall"
PCSL_OUTPUT_DIR="$OUT/pcsl"
CLDC_BUILD_DIR="$OUT/cldc"
CLDC_DIST_DIR="$CLDC_BUILD_DIR/javacall_i386_mingw/dist"
MIDP_OUTPUT_DIR="$OUT/midp"

case "${VKVM_JAPANESE_FONT_PROFILE:-}" in
    ""|legacy|compact|standard|roomy) ;;
    *) echo "japanese-font: VKVM_JAPANESE_FONT_PROFILE must be empty, legacy, compact, standard, or roomy" >&2; exit 2 ;;
esac
if [ "${1:-}" = "--print-config" ]; then
    printf '%s\t%s\n' \
        CROSS_PREFIX "$CROSS_PREFIX" \
        OUT "$OUT" \
        JAVACALL_OUTPUT_DIR "$JAVACALL_OUTPUT_DIR" \
        PCSL_OUTPUT_DIR "$PCSL_OUTPUT_DIR" \
        CLDC_BUILD_DIR "$CLDC_BUILD_DIR" \
        CLDC_DIST_DIR "$CLDC_DIST_DIR" \
        MIDP_OUTPUT_DIR "$MIDP_OUTPUT_DIR"
    exit 0
fi

FONT_DEFS=""
WINDOWS_CPPFLAGS="-Wno-error=narrowing -Wno-narrowing"
. "$ROOT/scripts/lib/japanese-font.sh"
vkvm_prepare_japanese_font "$ROOT" "windows-mingw-i386"
if [ -n "$VKVM_FONT_PROFILE" ]; then
    FONT_ID=2
    [ "$VKVM_FONT_PROFILE" = compact ] && FONT_ID=1
    [ "$VKVM_FONT_PROFILE" = roomy ] && FONT_ID=3
    FONT_DEFS="-I$VKVM_FONT_GENERATED_DIR -DVKVM_JAPANESE_FONT_HEADER=\\\"$VKVM_FONT_HEADER\\\" -DVKVM_JAPANESE_FONT_PROFILE_ID=$FONT_ID -DVKVM_JAPANESE_FONT_PROFILE=\\\"$VKVM_FONT_PROFILE\\\""
fi

. "$ROOT/scripts/lib/build-guard.sh"
vkvm_reexec_deterministic "$0" "$@"
WINDOWS_BUILD_SIG="windows-mingw-i386 $CROSS_PREFIX $FONT_DEFS font=$VKVM_FONT_SIGNATURE ${VKVM_EXTRA_DEFS:-} $JDK8 $("$JDK8/bin/javac" -version 2>&1)"
WINDOWS_BUILD_SIG+=" $(sha256sum "$ROOT/scripts/build-phoneme-windows-mingw.sh" "$ROOT/javacall/configuration/windows-mingw/environment.gmk")"
for dir in "$JAVACALL_OUTPUT_DIR" "$PCSL_OUTPUT_DIR" "$CLDC_BUILD_DIR" "$MIDP_OUTPUT_DIR"; do
    vkvm_flag_guard "$dir" "$WINDOWS_BUILD_SIG"
done

export JDK_DIR="$JDK8" PATH="$JDK8/bin:$ROOT/scripts:$PATH"
export JAVACALL_DIR="$PM/javacall" MICROMIDP_JAVACALL_DIR="$ROOT/javacall"
export TOOLS_DIR="$PM/tools" JVM_DIR="$PM/cldc"
export JVMWorkSpace="$PM/cldc" JVMBuildSpace="$CLDC_BUILD_DIR"
export JAVACALL_OUTPUT_DIR PCSL_OUTPUT_DIR CLDC_DIST_DIR MIDP_OUTPUT_DIR
export AR="${CROSS_PREFIX}ar" RANLIB="${CROSS_PREFIX}ranlib"
export SUBSYSTEM_EVENTS_MODULES=slave_mode USE_DYNAMIC_PERMISSIONS=false

mkdir -p "$JAVACALL_OUTPUT_DIR" "$PCSL_OUTPUT_DIR" "$CLDC_BUILD_DIR" "$MIDP_OUTPUT_DIR"

echo '=== 1/4 javacall ==='
env VKVM_EXTRA_DEFS="$FONT_DEFS ${VKVM_EXTRA_DEFS:-}" \
    make -C "$ROOT/javacall/configuration/windows-mingw" GNU_TOOLS_BINDIR="$CROSS_PREFIX"

echo '=== 2/4 PCSL ==='
make -C "$PM/pcsl" PCSL_PLATFORM=javacall_i386_gcc GNU_TOOLS_BINDIR="$CROSS_PREFIX" \
    NETWORK_MODULE=javacall FILE_MODULE=javacall
ln -sfn "javacall_i386" "$PCSL_OUTPUT_DIR/javacall_c"

echo '=== 3/4 CLDC: host generators, then the Windows target ==='
#
# The host preverifier, which romgen invokes and phoneME ships only for i386, arm and
# sparc. Without it romgen stops on a missing build/share/bin/linux_<arch>/preverify.
#
HOST_ARCH=$(case "$(uname -m)" in
            i[3-6]86|i86pc) echo i386 ;;
            sparc*|sun4u)   echo sparc ;;
            *)              uname -m ;;
            esac)
HOST_BIN="$PM/cldc/build/share/bin/linux_$HOST_ARCH"
if [ ! -x "$HOST_BIN/preverify" ]; then
    echo "--- host preverifier for linux_$HOST_ARCH ---"
    mkdir -p "$HOST_BIN"
    cp "$("$ROOT/scripts/build-host-preverifier.sh")" "$HOST_BIN/preverify"
fi

# GCC_PREFIX empty: these run on the machine doing the building.
( cd "$PM/cldc/build/javacall_i386_mingw" && \
  make romgen ENABLE_PCSL=true NO_STATIC_LINK=true target_arch=i386 GCC_PREFIX= )

# And now the target, with MinGW.
( cd "$PM/cldc/build/javacall_i386_mingw" && \
  make _product ENABLE_PCSL=true NO_STATIC_LINK=true GCC_PREFIX="$CROSS_PREFIX" )

echo '=== 4/4 MIDP ==='
#
# JAVACALL_PLATFORM names a directory of build fragments, not a claim about the OS; the
# interpreter is the C one and the only architecture in this build is the toolchain
# prefix. linux_i386_gcc is the fragment set that matches.
#
make -C "$PM/midp/build/javacall" JAVACALL_PLATFORM=linux_i386_gcc \
    TARGET_CPU=i386 HOST_CPU=i386 USE_JSR_293=false \
    USE_JSR_135=true JSR_135_DIR="$PM/jsr135" ABSTRACTIONS_DIR="$PM/abstractions" \
    USE_KDDIP="$USE_KDDIP" KDDIP_DIR="$PM/profiles/kddi" \
    GNU_TOOLS_DIR=/usr GNU_TOOLS_BINDIR="$CROSS_PREFIX" \
    EXTRA_CPPFLAGS="$WINDOWS_CPPFLAGS $FONT_DEFS ${EXTRA_CPPFLAGS:-}" \
    MICROMIDP_TARGET_CFLAGS="$WINDOWS_CPPFLAGS $FONT_DEFS ${MICROMIDP_TARGET_CFLAGS:-}" \
    GCC_LIBS='-lws2_32 -lwinmm -lpthread -lm' \
    SUBSYSTEM_EVENTS_MODULES=slave_mode USE_DYNAMIC_PERMISSIONS=false

#
# What the build actually produced, checked rather than assumed. A stack that compiles for
# the wrong ABI links and then fails on the user's machine, so the format is the check.
#
for f in "$JAVACALL_OUTPUT_DIR/lib/libjavacall.a" \
         "$PCSL_OUTPUT_DIR/javacall_i386/lib/libpcsl_network.a" \
         "$CLDC_DIST_DIR/lib/libcldc_vm.a" \
         "$MIDP_OUTPUT_DIR/bin/i386/libjvm.a"; do
    [ -f "$f" ] || { echo "missing: $f" >&2; exit 1; }
done
pe_description=$(file -b "$MIDP_OUTPUT_DIR/bin/i386/runMidlet.exe" 2>/dev/null)
case "$pe_description" in
    *"PE32 executable"*)
        case "$pe_description" in
            *80386*|*i386*) ;;
            *) echo "runMidlet.exe is not an Intel 32-bit PE binary: $pe_description" >&2; exit 1 ;;
        esac ;;
    *) echo "runMidlet.exe is not a 32-bit PE binary: $pe_description" >&2; exit 1 ;;
esac

echo
echo "built windows-mingw i386 stack: $OUT"
echo "For the libretro core: make -C targets/libretro platform=win WINDOWS_OUT=$OUT"
