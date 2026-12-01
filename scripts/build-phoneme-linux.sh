#!/usr/bin/env bash
# Build the shared Linux javacall -> PCSL -> CLDC C interpreter -> MIDP stack.
# ARM64 hosts keep the armhf ABI; x86-64 hosts use native gcc/g++ with -m32.
# No firmware SDK, JIT, or 64-bit VM port is involved.
set -euo pipefail

ROOT="${MICROMIDP_ROOT:-$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)}"
ROOT=$(cd "$ROOT" && pwd)
PM="$ROOT"
CONFIG_DIR="$ROOT/cldc/build/javacall_c_linux"

FONT_DEFS=""
case "${1:-}" in
    ''|--print-config) ;;
    *) echo "usage: $0 [--print-config] (RUNNER_ARCH=auto|armhf|i386)" >&2; exit 2 ;;
esac
[ "$#" -le 1 ] || { echo 'too many arguments' >&2; exit 2; }
config=$(make --no-print-directory -s -f "$ROOT/scripts/lib/linux-config.mk" \
    ROOT="$ROOT" print-linux-config)
if [ "${1:-}" = --print-config ]; then
    printf '%s\n' "$config"
    exit 0
fi
while IFS=$'\t' read -r key value; do
    case "$key" in
        LINUX_ARCH|RUNNER_CPU|RUNNER_CFLAGS|CLDC_ASM_ARCH|CROSS_PREFIX|LINUX_OUT|CLDC_CONFIG|JAVACALL_OUTPUT_DIR|PCSL_OUTPUT_DIR|CLDC_BUILD_DIR|CLDC_DIST_DIR|MIDP_OUTPUT_DIR)
            export "$key=$value" ;;
        *) echo "unexpected configuration key: $key" >&2; exit 1 ;;
    esac
done <<< "$config"

. "$ROOT/scripts/lib/japanese-font.sh"
vkvm_prepare_japanese_font "$ROOT" "linux-$LINUX_ARCH"
FONT_SET="${VKVM_FONT_SET:-legacy}"
FONT_TEXT_FILE="${VKVM_JAPANESE_FONT_TEXT_FILE:-}"
if [ -n "$VKVM_FONT_PROFILE" ]; then
    FONT_ID=2; [ "$VKVM_FONT_PROFILE" = compact ] && FONT_ID=1; [ "$VKVM_FONT_PROFILE" = roomy ] && FONT_ID=3
    FONT_DEFS="-I$VKVM_FONT_GENERATED_DIR -DVKVM_JAPANESE_FONT_HEADER=\\\"$VKVM_FONT_HEADER\\\" -DVKVM_JAPANESE_FONT_PROFILE_ID=$FONT_ID -DVKVM_JAPANESE_FONT_PROFILE=\\\"$VKVM_FONT_PROFILE\\\""
fi

[ "$(uname -s)" = Linux ] || { echo 'This script requires Linux.' >&2; exit 1; }
# Arbitrary cross-host generators are out of scope: they execute during the build.
#
# x86_64:armhf is the exception, for CI: the armhf generators run there through qemu-user
# (binfmt_misc, with QEMU_LD_PREFIX pointing at the cross sysroot). Nothing here arranges
# that; the execution probe below either runs an armhf binary or stops the build, so a
# host without it fails with the probe's message rather than halfway through romgen.
case "$(uname -m):$LINUX_ARCH" in
    x86_64:i386|i?86:i386|aarch64:armhf|arm64:armhf|armv7l:armhf|armv8l:armhf|x86_64:armhf) ;;
    *) echo "Cannot build $LINUX_ARCH generators on $(uname -m); use RUNNER_ARCH=auto." >&2; exit 1 ;;
esac
[ -d "$PM/cldc" ] || { echo "missing phoneME sources under $PM" >&2; exit 1; }

# Honor explicit JDK8/JAVA_HOME; retain the original ARM64 installation fallback.
JDK8="${JDK8:-${JAVA_HOME:-}}"
if [ -z "$JDK8" ]; then
    if [ -x /usr/lib/jvm/adoptopenjdk-8-hotspot-arm64/bin/javac ]; then
        JDK8=/usr/lib/jvm/adoptopenjdk-8-hotspot-arm64
    elif command -v javac >/dev/null; then
        JDK8=$(dirname "$(dirname "$(readlink -f "$(command -v javac)")")")
    fi
fi
[ -x "${JDK8:-}/bin/javac" ] || { echo 'Set JDK8 to a JDK 8 installation.' >&2; exit 1; }
JDK8=$(cd "$JDK8" && pwd)
javac_version=$("$JDK8/bin/javac" -version 2>&1)
case "$javac_version" in
    'javac 1.8.'*) ;;
    *) echo "JDK 8 is required; found $javac_version at $JDK8" >&2; exit 1 ;;
esac
export JDK_DIR="$JDK8" PATH="$JDK8/bin:$ROOT/scripts:$PATH"
HOST_CC="${HOST_CC:-gcc}"
for tool in "$HOST_CC" "${CROSS_PREFIX}gcc" "${CROSS_PREFIX}g++" \
    "${CROSS_PREFIX}ar" "${CROSS_PREFIX}ranlib" "${CROSS_PREFIX}as" "${CROSS_PREFIX}readelf"; do
    command -v "$tool" >/dev/null || { echo "missing tool: $tool" >&2; exit 1; }
done

. "$ROOT/scripts/lib/build-guard.sh"
vkvm_reexec_deterministic "$0" "$@"
probe_dir=$(mktemp -d)
trap 'rm -rf "$probe_dir"' EXIT
read -r -a abi_flags <<< "$RUNNER_CFLAGS"
echo "Linux runner: $LINUX_ARCH (${CROSS_PREFIX}gcc $RUNNER_CFLAGS)"
if ! "${CROSS_PREFIX}g++" -std=c++11 "${abi_flags[@]}" "$ROOT/scripts/lib/probe-ilp32.cpp" \
    -lpthread -lm -o "$probe_dir/probe"; then
    echo 'Need a 32-bit C/C++ toolchain (x86-64: gcc-multilib and g++-multilib).' >&2
    exit 1
fi
vkvm_check_elf32 "$CROSS_PREFIX" "$RUNNER_CPU" "$probe_dir/probe"
if ! "$probe_dir/probe"; then
    echo 'Cannot execute 32-bit binaries. Check the loader/kernel (ARM64 needs armhf execution support;' >&2
    echo 'x86-64 building armhf needs qemu-user-static with binfmt and QEMU_LD_PREFIX=/usr/arm-linux-gnueabihf).' >&2
    exit 1
fi

# Guard only architecture-specific build directories, never the dependency source.
USE_KDDIP="${USE_KDDIP:-false}"
if [ "$USE_KDDIP" = "true" ]; then
    USE_JAPANESE_CONV=true
else
    USE_JAPANESE_CONV="${USE_JAPANESE_CONV:-false}"
fi
signature="$(uname -m) $ROOT $CROSS_PREFIX $RUNNER_CFLAGS $FONT_DEFS font=$VKVM_FONT_SIGNATURE ${VKVM_EXTRA_DEFS:-} conv=$USE_JAPANESE_CONV kddip=$USE_KDDIP $JDK8 $javac_version"
signature+=" $("${CROSS_PREFIX}gcc" --version | head -1) $("${CROSS_PREFIX}g++" --version | head -1)"
signature+=" $(sha256sum "$CONFIG_DIR/Makefile" "$CONFIG_DIR/javacall_c_linux.cfg" \
    "$ROOT/scripts/lib/linux-config.mk" "$ROOT/scripts/build-phoneme-linux.sh")"
# A verifier fix must invalidate already-preverified/romized class libraries too.
signature+=" $(sha256sum "$PM/preverifier/src/"*.c "$PM/preverifier/src/"*.h)"
for dir in "$JAVACALL_OUTPUT_DIR" "$PCSL_OUTPUT_DIR" "$CLDC_BUILD_DIR" "$MIDP_OUTPUT_DIR"; do
    vkvm_flag_guard "$dir" "$signature"
done

export JAVACALL_DIR="$PM/javacall" MICROMIDP_JAVACALL_DIR="$ROOT/javacall"
export TOOLS_DIR="$PM/tools" JVM_DIR="$PM/cldc"
export JVMWorkSpace="$PM/cldc" JVMBuildSpace="$CLDC_BUILD_DIR"
export AR="${CROSS_PREFIX}ar" RANLIB="${CROSS_PREFIX}ranlib"
# These are shared behavior, not CPU-specific options.
export SUBSYSTEM_EVENTS_MODULES=slave_mode USE_DYNAMIC_PERMISSIONS=false

# Build the native verifier out of tree, before any CLDC Java compilation.
# -B also handles header changes: upstream's tiny Makefile has no header dependencies.
mkdir -p "$LINUX_OUT/preverifier"
make -B -C "$LINUX_OUT/preverifier" -f "$PM/preverifier/build/linux/Makefile" \
    TOP="$PM/preverifier" SRC_DIR="$PM/preverifier/src" \
    CC="$HOST_CC -std=gnu89 -fcommon" LD="$HOST_CC"
PREVERIFY_NATIVE="$LINUX_OUT/preverifier/preverify"

echo '=== 1/4 javacall ==='
env CFLAGS="$RUNNER_CFLAGS" CXXFLAGS="$RUNNER_CFLAGS" CPPFLAGS="$RUNNER_CFLAGS $FONT_DEFS" \
    LDFLAGS="$RUNNER_CFLAGS" make -C "$ROOT/javacall/configuration/linux" \
    GNU_TOOLS_BINDIR="$CROSS_PREFIX"

echo '=== 2/4 PCSL ==='
env CFLAGS="$RUNNER_CFLAGS" CPPFLAGS="$RUNNER_CFLAGS" make -C "$PM/pcsl" \
    PCSL_PLATFORM="javacall_${RUNNER_CPU}_gcc" GNU_TOOLS_BINDIR="$CROSS_PREFIX" \
    NETWORK_MODULE=javacall FILE_MODULE=javacall
ln -sfn "javacall_$RUNNER_CPU" "$PCSL_OUTPUT_DIR/javacall_c"

echo '=== 3/4 CLDC C interpreter ==='
# jvm.make adds -m32 to the generators whenever the HOST is x86. That is right for an i386
# build and wrong for armhf on an x86-64 host, where the generators come from the ARM cross
# compiler and run through qemu-user; there it is an unknown option. Empty it for armhf,
# where on an ARM host it is empty already.
CLDC_M32=()
[ "$LINUX_ARCH" != armhf ] || CLDC_M32=(M32_linux=)
make -C "$PM/cldc/build/$CLDC_CONFIG" ENABLE_PCSL=true NO_STATIC_LINK=true \
    GCC_PREFIX="$CROSS_PREFIX" target_arch="$CLDC_ASM_ARCH" USER_CFLAGS="$RUNNER_CFLAGS" \
    PREVERIFY_ORIGINAL="$PREVERIFY_NATIVE" "${CLDC_M32[@]}"

echo '=== 4/4 MIDP ==='
# Command-line EXTRA_CFLAGS would discard upstream include paths. The dedicated
# hook appends the ABI flags; LD_FLAGS is an environment value so make can append.
env EXTRA_CPPFLAGS="$RUNNER_CFLAGS $FONT_DEFS" LD_FLAGS="$RUNNER_CFLAGS" \
    make -C "$PM/midp/build/javacall" JAVACALL_PLATFORM="linux_${RUNNER_CPU}_gcc" \
    TARGET_CPU="$RUNNER_CPU" HOST_CPU="$RUNNER_CPU" USE_JSR_293=false \
    USE_JSR_135=true JSR_135_DIR="$PM/jsr135" ABSTRACTIONS_DIR="$PM/abstractions" \
    USE_JAPANESE_CONV="$USE_JAPANESE_CONV" \
    USE_KDDIP="$USE_KDDIP" KDDIP_DIR="$PM/profiles/kddi" \
    MICROMIDP_TARGET_CFLAGS="$RUNNER_CFLAGS $FONT_DEFS" GNU_TOOLS_DIR=/usr \
    GNU_TOOLS_BINDIR="$CROSS_PREFIX" GCC_LIBS='-lpthread -lm' \
    SUBSYSTEM_EVENTS_MODULES=slave_mode USE_DYNAMIC_PERMISSIONS=false

vkvm_check_elf32 "$CROSS_PREFIX" "$RUNNER_CPU" \
    "$JAVACALL_OUTPUT_DIR/lib/libjavacall.a" \
    "$PCSL_OUTPUT_DIR/javacall_$RUNNER_CPU/lib/"*.a \
    "$CLDC_DIST_DIR/lib/libcldc_vm.a" \
    "$MIDP_OUTPUT_DIR/bin/$RUNNER_CPU/libjvm.a" "$MIDP_OUTPUT_DIR/bin/$RUNNER_CPU/runMidlet"

printf '%s\n' "$CROSS_PREFIX" > "$LINUX_OUT/compiler-prefix"
echo "built $LINUX_ARCH stack: $LINUX_OUT"
echo "For standalone use and optional frontends, see docs/LINUX.md."
