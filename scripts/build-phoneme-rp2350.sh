#!/usr/bin/env bash
#
# Build phoneME's CLDC + MIDP for the RP2350: libjvm.a and libjavacall.a.
#
# WHY THIS TARGET NEEDS A HOST THAT CAN RUN 32-BIT ARM CODE
#
# CLDC HI's ROM image (the const image of every class MIDP needs, baked into flash) is
# produced by a generator -- romgen -- that runs DURING this build, on the machine doing
# the building, not on the RP2350. phoneME's own build system only knows how to build that
# generator for a small set of host configurations, and the one that reaches the real
# target configuration (`arch = c`, the interpreter this port uses) is armhf: the
# generator is compiled as a 32-bit ARM binary and then executed right there.
#
# So the build host needs to run 32-bit ARM binaries. Three ways, cheapest first:
#
#   x86-64 host            HOST_GCC_PREFIX= (empty) and apt install gcc-multilib. The
#                           generators are then built -m32 by the native compiler, which
#                           jvm.make already does on its own when host_arch is an x86 --
#                           nothing here has to know about it. Untested in this tree; the
#                           makefile logic was checked, an actual x86-64 build was not.
#   aarch64 host           The default. Often runs armhf natively already (AArch32
#                           compat). Check: `cat /proc/sys/fs/binfmt_misc/qemu-arm` -- if
#                           that registration does not exist and 32-bit ARM binaries still
#                           run, this is you. This is how the tree was verified.
#   qemu-user + binfmt      apt install qemu-user-static binfmt-support, then the default
#                           armhf toolchain runs under transparent emulation.
#
# WHY 32-BIT AT ALL
#
# Not a build accident: CLDC HI's object model is 32-bit by construction. Object
# references are stored as `int` (GlobalDefinitions.hpp: `_offset((int) native_addr)`) and
# there is not one _LP64 conditional anywhere in the VM sources. romgen embeds that model
# -- it builds the heap image the board will use -- so it has to think in 32-bit words.
# Making romgen a genuine 64-bit program means porting the object model, which is a real
# project; building it 32-bit is a compiler flag.
#
# This is a fact about the CLDC *build*, not about the RP2350 itself -- the board only
# ever runs the C interpreter, never a generator.
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
# Reject an unknown profile before checking host toolchains so configuration errors are
# deterministic even on a machine that cannot perform this target build.
case "${VKVM_JAPANESE_FONT_PROFILE:-}" in
    ''|legacy|compact|standard|roomy) ;;
    *) echo "VKVM_JAPANESE_FONT_PROFILE must be compact, standard, roomy, or empty" >&2; exit 2 ;;
esac
PM="${1:-$HERE}"
JDK8="${JDK8:?set JDK8 to a JDK 8 install; the MIDP sources need -source 1.3 -target 1.1, which only javac 8 still accepts}"
VKVM_JSR135_EARLY="${VKVM_JSR135:-0}"
if [ "$VKVM_JSR135_EARLY" = "1" ]; then _sfx="-audio"; else _sfx=""; fi
CLDC_BUILD="${CLDC_BUILD:-/tmp/build-cldc-rp2350$_sfx}"
MIDP_BUILD="${MIDP_BUILD:-/tmp/build-midp-rp2350$_sfx}"

if [ ! -d "$PM" ]; then
    echo "no phoneME sources at $PM" >&2
    exit 1
fi
#
# The toolchain the GENERATORS are built with -- not the one the board is built with.
#
# Empty means "the native compiler", which is what an x86-64 host wants: there the 32-bit
# build the generators need is -m32 (install gcc-multilib), and jvm.make already emits it
# when host_arch is an x86. On an aarch64 host there is no -m32, so a 32-bit ARM
# cross-compiler is used and the binaries it produces are run directly.
#
HOST_GCC_PREFIX="${HOST_GCC_PREFIX-arm-linux-gnueabihf-}"

for t in arm-none-eabi-gcc "${HOST_GCC_PREFIX}gcc"; do
    command -v "$t" >/dev/null || { echo "missing $t on PATH" >&2; exit 1; }
done

export JDK_DIR="$JDK8"
export JVMWorkSpace="$PM/cldc"
export JVMBuildSpace="$CLDC_BUILD"
export PCSL_OUTPUT_DIR="$PM/build-pcsl-rp2350$_sfx"
export JAVACALL_OUTPUT_DIR="$PM/build-javacall-rp2350$_sfx"
export JAVACALL_DIR="$PM/javacall"
export MICROMIDP_JAVACALL_DIR="$HERE/javacall"
export TOOLS_DIR="$PM/tools"
export JVM_DIR="$PM/cldc"
export CLDC_DIST_DIR="$CLDC_BUILD/javacall_rp2350/dist"
export MIDP_OUTPUT_DIR="$MIDP_BUILD"
export AR=arm-none-eabi-ar
export RANLIB=arm-none-eabi-ranlib
export PATH="$JDK8/bin:$HERE/scripts/bin:$PATH"

. "$HERE/scripts/lib/build-guard.sh"
vkvm_reexec_deterministic "$0" "$@"

#
# JSR-135, and therefore whether a MIDlet can make a sound at all.
#
# MIDP's own media subsystem is a stub -- Manager.playTone() checks its arguments and
# returns -- so the only path to javacall_media_* is JSR-135. It costs 165KB of flash
# (measured on the ESP32-S3), which is why this target did without it until the RP2350 got
# an amplifier and why it can still be turned off: the 2MB rp2350-usb-a cannot afford it.
#
# The firmware has to make room for it too. See VKVM_FS_OFFSET_KB in the board .cmake files;
# a board that keeps the old 1,344KB ceiling and builds this will not fit under it.
#
VKVM_JSR135="${VKVM_JSR135:-0}"

VKVM_TARGET_CFLAGS="-mcpu=cortex-m33 -mthumb -march=armv8-m.main+fp+dsp -mfloat-abi=softfp"
VKVM_FONT_CPPFLAGS=""
. "$HERE/scripts/lib/japanese-font.sh"
vkvm_prepare_japanese_font "$HERE" "rp2350"
VKVM_JAPANESE_FONT_SET="${VKVM_FONT_SET:-legacy}"
VKVM_JAPANESE_FONT_TEXT_FILE="${VKVM_JAPANESE_FONT_TEXT_FILE:-}"
if [ -n "$VKVM_FONT_PROFILE" ]; then
    VKVM_FONT_CPPFLAGS="-I$VKVM_FONT_GENERATED_DIR -DVKVM_JAPANESE_FONT_HEADER=\\\"$VKVM_FONT_HEADER\\\" -DVKVM_JAPANESE_FONT_PROFILE=\\\"$VKVM_FONT_PROFILE\\\""
    VKVM_TARGET_CFLAGS="$VKVM_TARGET_CFLAGS $VKVM_FONT_CPPFLAGS"
fi
#
# JSR-135 IS IN THE SIGNATURE, and it is the fourth entry in the list of things that have to
# be, for exactly the reason scripts/lib/build-guard.sh exists: MIDP generates its Java file
# list ONCE. Turning USE_JSR_135 on inside an existing build directory builds the new
# Configuration.jpp against the old list, and the error is "ImageAccess: cannot find symbol"
# inside a generated file -- which reads as broken source rather than as a stale directory.
#
USE_KDDIP="${USE_KDDIP:-false}"
case "$USE_KDDIP" in
    true|false) ;;
    *) echo "USE_KDDIP must be true or false" >&2; exit 1 ;;
esac
VKVM_BUILD_SIG="rp2350 arm-none-eabi- $VKVM_TARGET_CFLAGS font-provider=v2 jsr135=$VKVM_JSR135 font=$VKVM_FONT_SIGNATURE kddip=$USE_KDDIP"
vkvm_flag_guard "$JAVACALL_OUTPUT_DIR" "$VKVM_BUILD_SIG"
vkvm_flag_guard "$PCSL_OUTPUT_DIR"     "$VKVM_BUILD_SIG"
vkvm_flag_guard "$CLDC_BUILD"          "$VKVM_BUILD_SIG"
vkvm_flag_guard "$MIDP_BUILD"          "$VKVM_BUILD_SIG"

# MIDP's build wants a toolchain DIRECTORY, not a prefix on PATH (gcc.gmk takes
# GNU_TOOLS_BINDIR from GNU_TOOLS_DIR/bin/, and for a TARGET_CPU it does not recognise it
# hard-codes a path from 2004 instead). arm-none-eabi- is installed as prefixed binaries
# on PATH, not as a directory, so one is made here.
TOOLDIR="$HERE/scripts/bin/arm-none-eabi-toolchain"
mkdir -p "$TOOLDIR/bin"
for t in gcc g++ ar ranlib as ld nm objcopy strip readelf; do
    ln -sf "$(command -v arm-none-eabi-$t)" "$TOOLDIR/bin/$t"
done

mkdir -p "$CLDC_BUILD" "$MIDP_BUILD" "$HERE/scripts/bin"
cp "$HERE/scripts/mergelib" "$HERE/scripts/bin/mergelib"
chmod +x "$HERE/scripts/bin/mergelib"

run() { ( cd "$1" && eval "$2" ); }

echo "=== 1/4 javacall ==="
run "$HERE/javacall/configuration/rp2350" \
    "make GNU_TOOLS_BINDIR=arm-none-eabi- SUBSYSTEM_EVENTS_MODULES=slave_mode \
          VKVM_MMAPI_EVENTS=$VKVM_JSR135 VKVM_EXTRA_DEFS='$VKVM_FONT_CPPFLAGS'"

echo
echo "=== 2/4 pcsl ==="
run "$PM/pcsl" \
    "make PCSL_PLATFORM=javacall_armthumb_gcc GNU_TOOLS_BINDIR=arm-none-eabi- \
          NETWORK_MODULE=javacall FILE_MODULE=javacall"
ln -sfn javacall_armthumb "$PCSL_OUTPUT_DIR/javacall_c" 2>/dev/null || true

#
# THE HOST PREVERIFIER HAS TO BE IN THE TREE BEFORE romgen, NOT AFTER IT.
#
# CLDC's _loopgen step needs a preverifier built for the MACHINE DOING THE BUILDING, and it
# looks for it inside the source tree at build/share/bin/<host_os>_<host_arch>/. phoneME
# ships that binary for the hosts it shipped for -- i386, arm, sparc -- and for nothing
# since. On anything else the build stops with
#
#     No rule to make target '.../cldc/build/share/bin/linux_x86_64/preverify'
#
# which names a file nobody deleted and does not mention the preverifier it wants built.
#
# THIS WAS HIDDEN UNTIL THE SOURCES WERE TRACKED. While phoneME lived in an ignored
# vendor/ directory, a preverify left there by an earlier build stayed put and satisfied
# the rule for ever after. A clean clone never had it -- which is exactly the kind of thing
# tracking the sources was meant to expose, and it did, on the first CI run.
#
# The name is the build's own: host_os is hardcoded "linux" in the .cfg and host_arch is
# `uname -m` with three special cases, all of which map to names phoneME does ship. So the
# only ones that need this are the machines the archExpr passes through unchanged --
# x86_64 and aarch64 today.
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
    cp "$("$HERE/scripts/build-host-preverifier.sh")" "$HOST_BIN/preverify"
fi

echo
echo "=== 3/4 CLDC: host generators (armhf), then the RP2350 target ==="
run "$PM/cldc/build/javacall_rp2350" \
    "JVMWorkSpace=\"$PM/cldc\" JVMBuildSpace=\"$CLDC_BUILD\" \
     PCSL_OUTPUT_DIR=\"$PCSL_OUTPUT_DIR\" \
     JAVACALL_OUTPUT_DIR=\"$JAVACALL_OUTPUT_DIR\" JDK_DIR=\"$JDK8\" \
     make romgen ENABLE_PCSL=true NO_STATIC_LINK=true GCC_PREFIX=$HOST_GCC_PREFIX >/dev/null"

mkdir -p "$CLDC_BUILD/javacall_rp2350/dist/bin" "$CLDC_BUILD/javacall_rp2350/dist/lib"
cp "$("$HERE/scripts/build-host-preverifier.sh")" \
   "$CLDC_BUILD/javacall_rp2350/dist/bin/preverify"

# The standalone VM executable does not link here (arm-none-eabi has no libpthread) and
# is not needed -- only the archive is. -k so its failure does not also cancel the dist
# step that comes after it in the same rule.
run "$PM/cldc/build/javacall_rp2350" \
    "make -k _product ENABLE_PCSL=true NO_STATIC_LINK=true GCC_PREFIX=arm-none-eabi- || true"

TARGET_BIN="$CLDC_BUILD/javacall_rp2350/target/bin"
if [ ! -f "$TARGET_BIN/libcldc_vm.a" ]; then
    echo "CLDC did not produce libcldc_vm.a" >&2
    exit 1
fi
cp "$TARGET_BIN"/libcldc_vm*.a "$CLDC_BUILD/javacall_rp2350/dist/lib/"
cp "$CLDC_BUILD/javacall_rp2350/target/generated/jvmconfig.h" \
   "$CLDC_BUILD/javacall_rp2350/dist/include/"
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
cp "$PM/cldc/src/vm/cpu/c/kni_md.h" "$CLDC_BUILD/javacall_rp2350/dist/include/"
echo "CLDC: $(ls -l "$TARGET_BIN/libcldc_vm.a" | awk '{print $5}') bytes"

echo
echo "=== 4/4 MIDP ==="
# TARGET_CPU stays "armthumb", not "arm": MIDP selects which AMS implementation it builds
# by TARGET_CPU, and "arm" silently picks a different one with no display or AMS code in
# it at all -- the VM then still links and still runs, for one timeslice. The toolchain
# prefix is fixed through GNU_TOOLS_DIR instead, which gcc.gmk consults before TARGET_CPU.
#
# USE_JSR_135 GOES ON THE MIDP BUILD, NOT ONLY ON JAVACALL'S. Setting it on javacall alone
# compiles this project's multimedia.c and leaves MIDP building its own stub media
# subsystem, which calls none of it -- a MIDlet then plays nothing and nothing says why.
#
# ABSTRACTIONS_DIR is needed with it. Without it the failure is
# "/build/subsystem.gmk: No such file or directory", which does not name a JSR.
#
if [ "$VKVM_JSR135" = "1" ]; then
    JSR135_ARGS="USE_JSR_135=true JSR_135_DIR=$PM/jsr135 ABSTRACTIONS_DIR=$PM/abstractions"
else
    JSR135_ARGS=""
fi

run "$PM/midp/build/javacall" \
    "make JAVACALL_PLATFORM=linux_arm_gcc TARGET_CPU=armthumb HOST_CPU=arm USE_JSR_293=false \
          GNU_TOOLS_DIR=$TOOLDIR \
          USE_KDDIP=$USE_KDDIP KDDIP_DIR=\"$PM/profiles/kddi\" \
          MICROMIDP_TARGET_CFLAGS=\"$VKVM_TARGET_CFLAGS\" \
          $JSR135_ARGS \
          SUBSYSTEM_EVENTS_MODULES=slave_mode USE_DYNAMIC_PERMISSIONS=false \
          GNU_TOOLS_BINDIR=arm-none-eabi- || true"

if [ ! -f "$MIDP_BUILD/bin/armthumb/libjvm.a" ]; then
    echo "MIDP did not produce libjvm.a" >&2
    exit 1
fi
ls -l "$MIDP_BUILD/bin/armthumb/libjvm.a"

vkvm_check_arch arm-none-eabi- \
    "$MIDP_BUILD/bin/armthumb/libjvm.a" \
    "$JAVACALL_OUTPUT_DIR/lib/libjavacall.a"

if [ -n "$VKVM_FONT_PROFILE" ]; then
    if ! arm-none-eabi-nm -g "$JAVACALL_OUTPUT_DIR/lib/libjavacall.a" |
        awk '$2 ~ /^[RDB]$/ && $3 == "vkvm_japanese_font" { found=1 } END { exit !found }'; then
        echo "Japanese font archive has no generated $VKVM_FONT_PROFILE bitmap pack" >&2
        exit 1
    fi
fi

# Firmware-only builds inherit the exact pack used by this archive. This prevents a
# standard archive from being labelled roomy (or legacy) merely because the second command
# received a different environment.
FONT_METADATA="$JAVACALL_OUTPUT_DIR/japanese-font-build.env"
tmp_metadata="$FONT_METADATA.tmp.$$"
{
    printf 'profile=%s\n' "$VKVM_FONT_PROFILE"
    printf 'set=%s\n' "${VKVM_FONT_SET:-legacy}"
    printf 'text=%s\n' "${VKVM_JAPANESE_FONT_TEXT_FILE:-}"
    printf 'signature=%s\n' "$VKVM_FONT_SIGNATURE"
} > "$tmp_metadata"
mv -f "$tmp_metadata" "$FONT_METADATA"

echo
echo "done. MIDP_BUILD=$MIDP_BUILD  JAVACALL_OUT=$JAVACALL_OUTPUT_DIR"
echo "next: MIDP_BUILD=$MIDP_BUILD JAVACALL_OUT=$JAVACALL_OUTPUT_DIR scripts/build-rp2350.sh"
