#!/usr/bin/env bash
# Build the upstream phoneME Win32/x86 configuration with native MSVC tools.
set -euo pipefail

export PATH="${MICROMIDP_WINDOWS_PATH:?run this through build-phoneme-windows.ps1}"

ROOT="${MICROMIDP_ROOT:-$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)}"
ROOT=$(cd "$ROOT" && pwd)
PM="$ROOT"
WINDOWS_OUT="${WINDOWS_BUILD_ROOT:-$ROOT/build/windows/i386}"
JAVACALL_OUTPUT_DIR="$WINDOWS_OUT/javacall"
PCSL_OUTPUT_DIR="$WINDOWS_OUT/pcsl"
CLDC_BUILD_DIR="$WINDOWS_OUT/cldc"
CLDC_DIST_DIR="$CLDC_BUILD_DIR/javacall_i386_vc/dist"
MIDP_OUTPUT_DIR="$WINDOWS_OUT/midp"
PREVERIFY_NATIVE="$WINDOWS_OUT/preverifier/preverify.exe"
LOG_DIR="$WINDOWS_OUT/logs/${MICROMIDP_BUILD_KIND:-incremental}"

# Cygwin tools accept C:/... paths and MSVC requires them.  Keep the shell's own paths
# POSIX, but export every path consumed by a Windows executable in mixed Windows form.
PM_HOST=$(cygpath -m "$PM")
WINDOWS_OUT_HOST=$(cygpath -m "$WINDOWS_OUT")

required_tools=(git make bash find java javac jar.exe javap.exe cl.exe link.exe lib.exe rc.exe ml.exe dumpbin.exe cygpath "${MICROMIDP_UV:-uv}")
for tool in "${required_tools[@]}"; do
    command -v "$tool" >/dev/null || {
        echo "missing tool in build session: $tool" >&2
        exit 1
    }
done
case "$(command -v link.exe)" in
    /usr/bin/*)
        echo 'Cygwin link.exe shadows the MSVC linker.' >&2
        exit 1
        ;;
esac
case "$(command -v find)" in
    /usr/bin/find) ;;
    *) echo 'Cygwin find must precede Windows find.exe.' >&2; exit 1 ;;
esac

javac_version=$(javac -version 2>&1)
case "$javac_version" in
    'javac 1.8.'*) ;;
    *) echo "JDK 8 is required; found $javac_version" >&2; exit 1 ;;
esac

print_environment() {
    printf '%s\n' \
        "Visual Studio: ${MICROMIDP_VS_VERSION:-unknown}" \
        "MSVC tools: ${MICROMIDP_MSVC_VERSION:-unknown}" \
        "Windows SDK: ${MICROMIDP_WINDOWS_SDK_VERSION:-unknown}" \
        "Build invocation: ${MICROMIDP_BUILD_KIND:-not-applicable}" \
        "Cygwin: $(uname -srvmo)" \
        "GNU make: $(make --version | head -1)" \
        "Bash: ${BASH_VERSION}" \
        "Java: $(java -version 2>&1 | head -1)" \
        "javac: $javac_version"
    for tool in git cl.exe link.exe lib.exe rc.exe ml.exe dumpbin.exe; do
        printf '%s=%s\n' "$tool" "$(command -v "$tool")"
    done
}

if [ "${1:-}" = --check-env ]; then
    [ "$#" -eq 1 ] || { echo 'usage: build-phoneme-windows.sh [--check-env]' >&2; exit 2; }
    print_environment
    exit 0
fi
[ "$#" -eq 0 ] || { echo 'usage: build-phoneme-windows.sh [--check-env]' >&2; exit 2; }

[ -d "$PM/cldc" ] || {
    echo "missing phoneME sources under $PM" >&2
    exit 1
}
grep -q 'confirm with the actual name and signature' \
    "$PM/preverifier/src/classresolver.c" || {
    echo 'required microMIDP phoneME source changes are missing' >&2
    exit 1
}
grep -q '<winres.h>' "$PM/javacall/implementation/win32/midp/res/emulator.rc" || {
    echo 'required microMIDP Windows source changes are missing' >&2
    exit 1
}

mkdir -p "$LOG_DIR" "$WINDOWS_OUT/preverifier" "$CLDC_BUILD_DIR"
print_environment | tee "$LOG_DIR/environment.log"

export JDK_DIR
JDK_DIR=$(cygpath -m "$JDK8")
export JAVACALL_DIR="$PM_HOST/javacall"
export JAVACALL_OUTPUT_DIR="$WINDOWS_OUT_HOST/javacall"
export PCSL_OUTPUT_DIR="$WINDOWS_OUT_HOST/pcsl"
export CLDC_DIST_DIR="$WINDOWS_OUT_HOST/cldc/javacall_i386_vc/dist"
export MIDP_OUTPUT_DIR="$WINDOWS_OUT_HOST/midp"
export TOOLS_DIR="$PM_HOST/tools" TOOLS_OUTPUT_DIR="$WINDOWS_OUT_HOST/tools"
export JVM_DIR="$PM_HOST/cldc"
export JVMWorkSpace="$PM_HOST/cldc" JVMBuildSpace="$WINDOWS_OUT_HOST/cldc"

run_stage() {
    local name="$1"
    shift
    echo "=== $name ==="
    "$@" 2>&1 | tee "$LOG_DIR/$name.log"
}

run_stage 01-javacall \
    make -C "$PM/javacall/configuration/phoneMEFeature/win32_x86" \
        USE_STATIC_PROPERTIES=false USE_VERBOSE_MAKE=true

run_stage 02-pcsl \
    make -C "$PM/pcsl" PCSL_DIR="$PM_HOST/pcsl" \
        PCSL_PLATFORM=javacall_i386_vc USE_VERBOSE_MAKE=true

run_stage 03-preverifier \
    make -C "$WINDOWS_OUT/preverifier" \
        -f "$PM/preverifier/build/win32/Makefile" \
        TOP="$PM_HOST/preverifier" SRC_DIR="$PM_HOST/preverifier/src"

run_stage 04-cldc \
    make -C "$PM/cldc/build/javacall_i386_vc" \
        ENABLE_PCSL=true NO_STATIC_LINK=true \
        PREVERIFY_ORIGINAL="$(cygpath -m "$PREVERIFY_NATIVE")" \
        product

run_stage 05-midp \
    make -C "$PM/midp/build/javacall" \
        MIDP_DIR="$PM_HOST/midp" \
        JAVACALL_PLATFORM=win32_i386_vc USE_JSR_293=false

run_stage 06-sample \
    bash "$ROOT/scripts/build-midlet-windows.sh"

verify_outputs() {
    local file output
    for file in \
        "$PREVERIFY_NATIVE" \
        "$CLDC_BUILD_DIR/javacall_i386_vc/loopgen/app/loopgen.exe" \
        "$CLDC_BUILD_DIR/javacall_i386_vc/romgen/app/romgen.exe" \
        "$MIDP_OUTPUT_DIR/bin/i386/runMidlet.exe"; do
        [ -f "$file" ] || { echo "missing output: $file" >&2; return 1; }
        output=$(dumpbin.exe /headers "$(cygpath -m "$file")")
        printf '\n[%s]\n' "$file"
        printf '%s\n' "$output" | grep -Ei '14C machine|32 bit word machine|subsystem \('
        printf '%s\n' "$output" | grep -qi '14C machine (x86)' || {
            echo "not an x86 PE image: $file" >&2
            return 1
        }
    done
}

run_stage 07-verify verify_outputs

printf 'Windows x86 phoneME stack built at %s\n' "$WINDOWS_OUT"
