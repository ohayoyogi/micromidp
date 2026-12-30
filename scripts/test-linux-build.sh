#!/usr/bin/env bash
# Configuration, ABI guards, and architecture-isolated clean. No JDK/phoneME build.
set -euo pipefail
ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
TEST_DIR=$(mktemp -d)
trap 'rm -rf "$TEST_DIR"' EXIT
unset RUNNER_ARCH CROSS_PREFIX LINUX_HOST_ARCH LINUX_BUILD_ROOT LIBRETRO_HOST_ARCH LIBRETRO_BUILD_ROOT
. "$ROOT/scripts/lib/build-guard.sh"

config() {
    make --no-print-directory -s -f "$ROOT/scripts/lib/linux-config.mk" \
        ROOT="$ROOT" print-linux-config "$@"
}
expect() {
    local data="$1" key="$2" value="$3" separator="${4:-$'\t'}"
    case $'\n'"$data"$'\n' in
        *$'\n'"${key}${separator}${value}"$'\n'*) ;;
        *) echo "expected $key=$value" >&2; exit 1 ;;
    esac
}

x86=$(config LINUX_HOST_ARCH=x86_64)
expect "$x86" LINUX_ARCH i386
expect "$x86" RUNNER_CPU i386
expect "$x86" RUNNER_CFLAGS -m32
expect "$x86" CROSS_PREFIX ''
expect "$x86" LINUX_OUT "$ROOT/build/linux/i386"
for host in aarch64 arm64; do
    arm=$(config LINUX_HOST_ARCH="$host")
    expect "$arm" LINUX_ARCH armhf
    expect "$arm" RUNNER_CPU arm
    expect "$arm" RUNNER_CFLAGS ''
    expect "$arm" CROSS_PREFIX arm-linux-gnueabihf-
    expect "$arm" LINUX_OUT "$ROOT/build/linux/armhf"
done
for host in armv7l armv8l; do
    arm=$(config LINUX_HOST_ARCH="$host")
    expect "$arm" LINUX_ARCH armhf
    expect "$arm" RUNNER_CPU arm
    expect "$arm" RUNNER_CFLAGS ''
    expect "$arm" CROSS_PREFIX ''
    expect "$arm" LINUX_OUT "$ROOT/build/linux/armhf"
done
# The CPU floor is left to the compiler unless the caller sets one (the ARMv6 container builds this way).
v7='-march=armv7-a -mfpu=vfpv3-d16 -mfloat-abi=hard'
expect "$(config LINUX_HOST_ARCH=aarch64 LINUX_ARMHF_CFLAGS="$v7")" RUNNER_CFLAGS "$v7"
expect "$(env LINUX_ARMHF_CFLAGS="$v7" make --no-print-directory -s -f "$ROOT/scripts/lib/linux-config.mk" \
          ROOT="$ROOT" LINUX_HOST_ARCH=aarch64 print-linux-config)" RUNNER_CFLAGS "$v7"
expect "$(config RUNNER_ARCH=armhf CROSS_PREFIX=)" CROSS_PREFIX ''
expect "$(config RUNNER_ARCH=i386 CROSS_PREFIX=/opt/test/bin/)" CROSS_PREFIX /opt/test/bin/
# GitHub Actions exports its host as RUNNER_ARCH=X64/ARM64. It must not override this
# project's i386/armhf selector, while an explicit command-line typo must still fail.
gha_x86=$(RUNNER_ARCH=X64 make --no-print-directory -s \
    -f "$ROOT/scripts/lib/linux-config.mk" ROOT="$ROOT" print-linux-config \
    LINUX_HOST_ARCH=x86_64)
expect "$gha_x86" LINUX_ARCH i386
gha_arm=$(RUNNER_ARCH=ARM64 make --no-print-directory -s \
    -f "$ROOT/scripts/lib/linux-config.mk" ROOT="$ROOT" print-linux-config \
    LINUX_HOST_ARCH=aarch64)
expect "$gha_arm" LINUX_ARCH armhf
if config RUNNER_ARCH=bad >"$TEST_DIR/invalid.log" 2>&1; then
    echo 'invalid RUNNER_ARCH accepted' >&2; exit 1
fi
if config LINUX_HOST_ARCH=riscv64 >"$TEST_DIR/invalid-host.log" 2>&1; then
    echo 'unsupported host accepted' >&2; exit 1
fi

# The entrypoint and core consume exactly the same table.
script_config=$(LINUX_HOST_ARCH=x86_64 "$ROOT/scripts/build-phoneme-linux.sh" --print-config)
[ "$script_config" = "$x86" ]
core_config=$(make --no-print-directory -s -C "$ROOT/targets/libretro" \
    print-linux-config LINUX_HOST_ARCH=x86_64)
[ "$core_config" = "$x86" ]
relative_script=$(LINUX_HOST_ARCH=x86_64 LINUX_BUILD_ROOT=out/native \
    "$ROOT/scripts/build-phoneme-linux.sh" --print-config)
relative_core=$(make --no-print-directory -s -C "$ROOT/targets/libretro" \
    print-linux-config LINUX_HOST_ARCH=x86_64 LINUX_BUILD_ROOT=out/native)
[ "$relative_script" = "$relative_core" ]
expect "$relative_script" LINUX_OUT "$ROOT/out/native/i386"

# Legacy entrypoints/inputs still resolve the same stack; new names take priority.
legacy=$(LIBRETRO_HOST_ARCH=x86_64 "$ROOT/scripts/build-phoneme-libretro.sh" --print-config)
expect "$legacy" LIBRETRO_ARCH i386
expect "$legacy" LIBRETRO_OUT "$ROOT/build/linux/i386"
legacy_make=$(make --no-print-directory -s -f "$ROOT/scripts/lib/libretro-config.mk" \
    LIBRETRO_HOST_ARCH=x86_64)
[ "$legacy_make" = "$legacy" ]
legacy_core=$(make --no-print-directory -s -C "$ROOT/targets/libretro" \
    print-libretro-config LIBRETRO_HOST_ARCH=x86_64)
[ "$legacy_core" = "$legacy" ]
expect "$(config LIBRETRO_HOST_ARCH=arm64)" LINUX_ARCH armhf
expect "$(config LIBRETRO_HOST_ARCH=arm64 LINUX_HOST_ARCH=x86_64)" LINUX_ARCH i386
expect "$(config RUNNER_ARCH=i386 LIBRETRO_BUILD_ROOT=out/legacy)" LINUX_OUT "$ROOT/out/legacy/i386"
expect "$(config RUNNER_ARCH=i386 LIBRETRO_BUILD_ROOT=out/legacy LINUX_BUILD_ROOT=out/linux)" \
    LINUX_OUT "$ROOT/out/linux/i386"
legacy_script=$(LIBRETRO_HOST_ARCH=x86_64 LIBRETRO_BUILD_ROOT=out/legacy \
    "$ROOT/scripts/build-phoneme-libretro.sh" --print-config)
legacy_core=$(make --no-print-directory -s -C "$ROOT/targets/libretro" \
    print-libretro-config LIBRETRO_HOST_ARCH=x86_64 LIBRETRO_BUILD_ROOT=out/legacy)
[ "$legacy_script" = "$legacy_core" ]
if "$ROOT/scripts/build-phoneme-libretro.sh" --print-config unexpected >"$TEST_DIR/legacy-error.log" 2>&1; then
    echo 'legacy wrapper swallowed an argument error' >&2; exit 1
fi

# The assembler mode follows the file being assembled, never the machine running make.
# Evaluate the directly managed source expression so prefix spellings cannot accidentally
# become the target discriminator again.
sed -n '/^AS32_FLAG = /p' "$ROOT/cldc/build/share/jvm.make" \
    > "$TEST_DIR/as32.mk"
cat >> "$TEST_DIR/as32.mk" <<'MAKE'
print:
	@printf '%s\n' '$(AS32_FLAG)'
MAKE
for arch in i386 i486 i586 i686 x86 x86_64; do
    [ "$(make --no-print-directory -s -f "$TEST_DIR/as32.mk" print target_arch="$arch")" = --32 ]
done
for arch in aarch64 arm armhf xtensa; do
    [ -z "$(make --no-print-directory -s -f "$TEST_DIR/as32.mk" print target_arch="$arch")" ]
done

# MIDlet image staging resolves the canonical Linux stack and architecture-isolated
# frontend through the shared table. --print-config intentionally stops before Docker.
image_root="$TEST_DIR/image"
mkdir -p "$image_root/linux/i386/cldc/javacall_c_linux/dist/lib" \
    "$image_root/linux/i386/midp" "$image_root/libretro/i386"
touch "$image_root/linux/i386/cldc/javacall_c_linux/dist/lib/cldc_classes.zip" \
    "$image_root/linux/i386/midp/classes.zip"
image_config=$(RUNNER_ARCH=i386 LINUX_BUILD_ROOT="$image_root/linux" \
    LIBRETRO_BUILD_ROOT="$image_root/libretro" \
    "$ROOT/scripts/build-midlet-image.sh" --print-config)
expect "$image_config" CLDC_ZIP \
    "$image_root/linux/i386/cldc/javacall_c_linux/dist/lib/cldc_classes.zip"
expect "$image_config" MIDP_ZIP "$image_root/linux/i386/midp/classes.zip"
expect "$image_config" MIDP_OUTPUT_DIR "$image_root/linux/i386/midp"
expect "$image_config" RUNNER "$image_root/libretro/i386/test_frontend_pme"

# Populate a synthetic stack for dry-run checks, without touching build outputs.
for arch in i386 armhf; do
    cpu=i386; [ "$arch" != armhf ] || cpu=arm
    out="$TEST_DIR/build/$arch"
    mkdir -p "$TEST_DIR/adapter/$arch/obj" "$out/midp/bin/$cpu" "$out/javacall/lib" \
        "$out/pcsl/javacall_$cpu/lib" "$out/cldc/javacall_c_linux/dist/include"
    touch "$TEST_DIR/adapter/$arch/obj/keep" "$out/midp/bin/$cpu/libjvm.a" "$out/javacall/lib/libjavacall.a" \
        "$out/cldc/javacall_c_linux/dist/include/jvmconfig.h"
    for lib in file memory network print string escfilenames; do
        touch "$out/pcsl/javacall_$cpu/lib/libpcsl_$lib.a"
    done
    make --no-print-directory -n -C "$ROOT/targets/libretro" frontend \
        RUNNER_ARCH="$arch" LINUX_BUILD_ROOT="$TEST_DIR/build" LIBRETRO_BUILD_ROOT="$TEST_DIR/adapter" > "$TEST_DIR/$arch.make"
    grep -q "midp/bin/$cpu/libjvm.a" "$TEST_DIR/$arch.make"
    grep -Fq "$TEST_DIR/adapter/$arch/micromidp_libretro.a" "$TEST_DIR/$arch.make"
    grep -Fq "$TEST_DIR/build/$arch/midp/bin/$cpu/libjvm.a" "$TEST_DIR/$arch.make"
done
grep -E 'gcc .* -m32 .* -DVITAKVM_STATIC_CORE' "$TEST_DIR/i386.make" >/dev/null
if grep -q -- '-m32' "$TEST_DIR/armhf.make"; then
    echo 'i386 ABI flags leaked into armhf' >&2; exit 1
fi
if grep -q -- '-march=armv7-a' "$TEST_DIR/armhf.make"; then
    echo 'an ARMv7 floor reached a build that did not ask for one' >&2; exit 1
fi
make --no-print-directory -n -C "$ROOT/targets/libretro" frontend \
    RUNNER_ARCH=armhf LINUX_ARMHF_CFLAGS="$v7" LINUX_BUILD_ROOT="$TEST_DIR/build" \
    LIBRETRO_BUILD_ROOT="$TEST_DIR/adapter" > "$TEST_DIR/armhf-v7.make"
grep -q -- "$v7" "$TEST_DIR/armhf-v7.make"

# Shared/PIC output is isolated and the verification frontend uses dlopen rather than
# accidentally linking the core into itself.
mkdir -p "$TEST_DIR/build/armhf-pic/cldc/javacall_c_linux/dist/include" \
    "$TEST_DIR/build/armhf-pic/midp/bin/arm" \
    "$TEST_DIR/build/armhf-pic/javacall/lib" \
    "$TEST_DIR/build/armhf-pic/pcsl/javacall_arm/lib"
touch "$TEST_DIR/build/armhf-pic/cldc/javacall_c_linux/dist/include/jvmconfig.h" \
    "$TEST_DIR/build/armhf-pic/midp/bin/arm/libjvm.a" \
    "$TEST_DIR/build/armhf-pic/javacall/lib/libjavacall.a"
for lib in file memory network print string escfilenames; do
    touch "$TEST_DIR/build/armhf-pic/pcsl/javacall_arm/lib/libpcsl_$lib.a"
done
make --no-print-directory -n -C "$ROOT/targets/libretro" dynamic-frontend \
    RUNNER_ARCH=armhf LINUX_HOST_ARCH=aarch64 LINUX_PIC=1 SHARED=1 \
    LINUX_BUILD_ROOT="$TEST_DIR/build" LIBRETRO_BUILD_ROOT="$TEST_DIR/adapter" \
    > "$TEST_DIR/armhf-shared.make"
grep -Fq "$TEST_DIR/adapter/armhf-pic/micromidp_libretro.so" "$TEST_DIR/armhf-shared.make"
grep -Fq "$TEST_DIR/adapter/armhf-pic/test_frontend_dynamic" "$TEST_DIR/armhf-shared.make"
grep -q -- '-ldl' "$TEST_DIR/armhf-shared.make"
if grep -q -- 'DVITAKVM_STATIC_CORE' "$TEST_DIR/armhf-shared.make"; then
    echo 'dynamic frontend was built in static mode' >&2; exit 1
fi
printf '%s\n' custom- > "$TEST_DIR/build/i386/compiler-prefix"
toolchain=$(make --no-print-directory -s -C "$ROOT/targets/libretro" print-config \
    RUNNER_ARCH=i386 LINUX_BUILD_ROOT="$TEST_DIR/build" LIBRETRO_BUILD_ROOT="$TEST_DIR/adapter")
expect "$toolchain" PREFIX custom- =
toolchain=$(make --no-print-directory -s -C "$ROOT/targets/libretro" print-config \
    RUNNER_ARCH=i386 LINUX_BUILD_ROOT="$TEST_DIR/build" LIBRETRO_BUILD_ROOT="$TEST_DIR/adapter" CROSS_PREFIX=override-)
expect "$toolchain" PREFIX override- =
make --no-print-directory -s -C "$ROOT/targets/libretro" clean \
    RUNNER_ARCH=i386 LINUX_BUILD_ROOT="$TEST_DIR/build" LIBRETRO_BUILD_ROOT="$TEST_DIR/adapter"
[ ! -d "$TEST_DIR/adapter/i386/obj" ]
[ -f "$TEST_DIR/adapter/armhf/obj/keep" ]
[ -f "$TEST_DIR/build/i386/midp/bin/i386/libjvm.a" ]
vita=$(make --no-print-directory -s -C "$ROOT/targets/libretro" platform=vita print-config)
expect "$vita" PREFIX arm-vita-eabi- =
expect "$vita" CLDC_DIST /tmp/build-cldc-vita/javacall_vita/dist =

# Actual ELF32/ELF64 objects require no runtime libraries and are never executed.
if [ "$(uname -m)" = x86_64 ] && command -v gcc >/dev/null; then
    gcc -m32 -c -x c /dev/null -o "$TEST_DIR/i386.o"
    gcc -m64 -c -x c /dev/null -o "$TEST_DIR/amd64.o"
    ar rcs "$TEST_DIR/good.a" "$TEST_DIR/i386.o"
    ar rcs "$TEST_DIR/empty.a"
    ar rcs "$TEST_DIR/mixed.a" "$TEST_DIR/i386.o" "$TEST_DIR/amd64.o"
    vkvm_check_elf32 '' i386 "$TEST_DIR/good.a"
    for bad in "$TEST_DIR/mixed.a" "$TEST_DIR/amd64.o" "$TEST_DIR/empty.a" "$TEST_DIR/missing.a"; do
        if vkvm_check_elf32 '' i386 "$bad" >"$TEST_DIR/elf.log" 2>&1; then
            echo "bad ELF accepted: $bad" >&2; exit 1
        fi
    done
    if vkvm_check_elf32 '' arm "$TEST_DIR/good.a" >"$TEST_DIR/elf.log" 2>&1; then
        echo 'i386 object accepted as ARM' >&2; exit 1
    fi
fi
echo 'Linux build configuration tests: OK'
