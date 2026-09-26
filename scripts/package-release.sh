#!/usr/bin/env bash
#
# Build the package for one distribution configuration, from one commit.
#
#   JDK8=/path/to/jdk8 PICO_SDK_PATH=/path/to/pico-sdk scripts/package-release.sh pico2
#   JDK8=/path/to/jdk8 scripts/package-release.sh esp32s3-nano
#   ... scripts/package-release.sh --rev v0.1.0-rc1 pico2
#
# Output:
#   out/release/micromidp-<version>-<config>.zip(.sha256)     pico2: what a user downloads
#   out/release/micromidp-<version>-<config>.tar.gz(.sha256)  linux-sbc: the same, as a tarball
#                                                             so that run.sh stays executable
#   out/verify/micromidp-<version>-<config>.zip(.sha256)      esp32s3-nano: verification only
#
# The archive holds the image, MANIFEST.txt (what was built, from what, with which effective
# settings), SHA256SUMS, a README, SOURCE.txt and the licences of everything linked in.
#
# WHY ESP32-S3 GOES TO out/verify AND NOT out/release
#
# The ESP32-S3 firmware links ESP-IDF, whose own code is Apache-2.0, and micromidp and
# phoneME are GPLv2 with no linking exception. The FSF holds Apache-2.0 incompatible with
# GPLv2, and the section 3 system-library exception does not cover a component that
# accompanies the executable -- which a statically linked RTOS does. So that configuration is
# built from source by whoever uses it (#63); this script still builds and
# checks it, so that the maximum configuration is exercised on every candidate, but its
# package is not a release asset.
#
# WHY A FRESH WORKTREE AND NOT THIS CHECKOUT
#
# The package is built from `git worktree add` at the requested commit, with its own CLDC and
# MIDP build directories. Two things this project has been bitten by cannot reach it that way:
# an edit that was never committed (an image nobody can rebuild -- and the kind that gets sent
# to somebody with hardware), and a stale object from an earlier build with other flags,
# which links, runs, and answers differently. The cost is a full build every time. A release
# is the one build where that is the right trade.
#
# WHY THE EFFECTIVE SETTINGS ARE READ BACK AND CHECKED
#
# Four settings reached the build or did not, in one week, without anybody noticing (#85,
# #87). So the configuration below says what it expects, and the script preprocesses the
# firmware's own sources with the build's own flags -- the values the banner prints, the
# ones that won -- and refuses to package if any differ. The manifest records those values,
# not the ones that were asked for.
#
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"

LITTLEFS_TAG="${LITTLEFS_TAG:-v2.11.3}"
LITTLEFS_URL="${LITTLEFS_URL:-https://github.com/littlefs-project/littlefs}"
REPO_URL="${REPO_URL:-https://github.com/ohayoyogi/micromidp}"
IDF_IMAGE="${IDF_IMAGE:-espressif/idf:release-v5.3}"

usage() {
    cat >&2 <<EOF
usage: $0 [--rev <commit>] <config>

configs:
  pico2          Raspberry Pi Pico 2, ILI9341, 176x220, no audio, PlanetJump   (release)
  esp32s3-nano   Waveshare ESP32-S3-Nano, ILI9341, 240x320, audio, AMS         (verify only)
  linux-sbc      Raspberry Pi 4 / Pi 2, 32-bit RetroArch core (ARMv7 hard-float) (release;
                 built inside docker/linux-sbc-build, glibc 2.36)

environment:
  JDK8            JDK 8 install (required)
  PICO_SDK_PATH   pico-sdk checkout (pico2)
  IDF_IMAGE       ESP-IDF container (esp32s3-nano; default $IDF_IMAGE)
  LITTLEFS_URL    where to clone littlefs $LITTLEFS_TAG from (default: GitHub; a local clone works)
  MICROMIDP_VERSION  version string in the file name (default: git describe of the commit)
  RELEASE_WORK    work directory (default: build/release)
EOF
    exit 2
}

REV=HEAD
while [ $# -gt 0 ]; do
    case "$1" in
        --rev) REV="${2:?--rev needs a commit}"; shift 2 ;;
        -h|--help) usage ;;
        -*) usage ;;
        *) break ;;
    esac
done
[ $# -eq 1 ] || usage
CONFIG="$1"

#
# THE DISTRIBUTION CONFIGURATIONS (#63).
#
# BUILD_ENV is what is passed to the build; EXPECT is what the firmware must turn out to
# hold. They are written out even where they equal the defaults, because a default that
# moves should stop the release rather than change what it ships.
#
case "$CONFIG" in
    pico2)
        TARGET=rp2350
        BOARD=pico2
        APPS=(planetjump.jar)
        BUILD_ENV=(VKVM_BOARD=pico2 VKVM_PANEL=ILI9341 VKVM_AUDIO=OFF VKVM_BOOT_MODE=midlet)
        EXPECT=(
            board="Raspberry Pi Pico 2"
            panel=ILI9341
            canvas=176x220
            audio=off
            boot=midlet
            heap_kb=256
            pool_kb=288
            flash_kb=4096
        )
        SETUP_DOC=docs/SETUP-PICO2.md
        OUT="$HERE/out/release"
        ;;
    esp32s3-nano)
        TARGET=esp32s3
        BOARD=esp32s3-nano
        # In install order; the AMS lists them in this order too.
        APPS=(planetjump.jar starraid.jar manyballs.jar text.jar size.jar rms.jar audiotest.jar)
        BUILD_ENV=(VKVM_BOARD=esp32s3-nano VKVM_PANEL=ILI9341 VKVM_SCREEN=240x320
                   VKVM_BOOT_MODE=ams
                   "VKVM_CONTENT_INCLUDE=text.jar size.jar rms.jar audiotest.jar")
        EXPECT=(
            board="Waveshare ESP32-S3-Nano (ESP32-S3R8)"
            panel=ILI9341
            canvas=240x320
            audio=on
            boot=ams
            keypad=mcp23017
            heap_kb=1024
            pool_kb=1088
        )
        SETUP_DOC=docs/SETUP-ESP32S3-NANO.md
        OUT="$HERE/out/verify"
        ;;
    linux-sbc)
        TARGET=libretro
        BOARD=linux-armv7
        APPS=(planetjump.jar starraid.jar manyballs.jar text.jar size.jar rms.jar audiotest.jar bench.jar)
        # The ARMv7 floor is this package's promise, so it is stated here rather than
        # defaulted in scripts/lib/linux-config.mk (where it broke the ARMv6 build, #93).
        BUILD_ENV=(RUNNER_ARCH=armhf LINUX_PIC=1 SHARED=1
                   "LINUX_ARMHF_CFLAGS=-march=armv7-a -mfpu=vfpv3-d16 -mfloat-abi=hard"
                   "VKVM_CONTENT_INCLUDE=text.jar size.jar rms.jar audiotest.jar")
        # The oldest glibc the package must load on: Raspberry Pi OS bookworm (Debian 12),
        # which Imager offers as Legacy; the current trixie has 2.41. Built against a newer
        # sysroot, the core asked for GLIBC_2.38 (fmod, __isoc23_sscanf) and did not load on
        # bookworm.
        GLIBC_MAX=2.36
        # What the core must be: one ARMv7 hard-float shared object that a 32-bit RetroArch
        # dlopen()s on Pi 2 and Pi 4 alike -- not ARM64, not ARMv6, not the static archive.
        EXPECT=(
            elf_class=ELF32
            elf_machine=ARM
            elf_type=DYN
            cpu_arch=v7
            "vfp_args=VFP registers"
        )
        SETUP_DOC=docs/LINUX-SBC.md
        OUT="$HERE/out/release"
        ;;
    *)
        echo "unknown config '$CONFIG'" >&2
        usage
        ;;
esac

JDK8="${JDK8:?set JDK8 to a JDK 8 install}"

#
# linux-sbc is built inside docker/linux-sbc-build (Debian 12, glibc 2.36), whatever
# the host is: the glibc the cross compiler links against is the oldest one the package can
# load on, and that has to be the Pi's, not this machine's. So on the host this script only
# builds the image and runs itself again inside it.
#
if [ "$TARGET" = libretro ] && [ -z "${MICROMIDP_IN_SBC_CONTAINER:-}" ]; then
    command -v docker >/dev/null || { echo "linux-sbc builds in docker/linux-sbc-build; docker is required" >&2; exit 1; }
    JDK8=$(cd "$JDK8" && pwd -P)
    SBC_IMAGE="${SBC_IMAGE:-micromidp-linux-sbc-build}"
    echo "-- build image $SBC_IMAGE (docker/linux-sbc-build)"
    docker build -q -t "$SBC_IMAGE" "$HERE/docker/linux-sbc-build" >/dev/null
    QEMU=()
    if [ "$(uname -m)" = x86_64 ]; then
        # armhf runs through qemu-user. Unless binfmt opened the interpreter when it was
        # registered (flag F), the kernel looks it up inside the container, so mount it.
        reg=/proc/sys/fs/binfmt_misc/qemu-arm
        [ -r "$reg" ] || { echo "x86-64 needs qemu-user-static registered with binfmt for armhf" >&2; exit 1; }
        if ! sed -n 's/^flags: //p' "$reg" | grep -q F; then
            interp=$(sed -n 's/^interpreter //p' "$reg")
            QEMU=(-v "$interp:$interp:ro")
            [ "$(readlink -f "$interp")" = "$interp" ] ||
                QEMU+=(-v "$(readlink -f "$interp"):$(readlink -f "$interp"):ro")
        fi
    fi
    exec docker run --rm -u "$(id -u):$(id -g)" -e HOME=/tmp -e MICROMIDP_IN_SBC_CONTAINER=1 \
        -e JDK8="$JDK8" -e MICROMIDP_VERSION="${MICROMIDP_VERSION:-}" \
        -e RELEASE_WORK="${RELEASE_WORK:-}" -e REPO_URL="$REPO_URL" \
        -v "$JDK8:$JDK8:ro" -v "$HERE:$HERE" "${QEMU[@]}" -w "$HERE" "$SBC_IMAGE" \
        "$HERE/scripts/package-release.sh" --rev "$REV" "$CONFIG"
fi

case "$TARGET" in
    rp2350)  PICO_SDK_PATH="${PICO_SDK_PATH:?set PICO_SDK_PATH to a pico-sdk checkout}" ;;
    esp32s3) command -v docker >/dev/null || { echo "esp32s3 builds in $IDF_IMAGE; docker is required" >&2; exit 1; } ;;
    libretro) command -v readelf >/dev/null || { echo "linux-sbc checks the core with readelf" >&2; exit 1; } ;;
esac

SHA=$(git -C "$HERE" rev-parse --verify "$REV^{commit}")
SHORT=$(git -C "$HERE" rev-parse --short=9 "$SHA")
VERSION="${MICROMIDP_VERSION:-$(git -C "$HERE" describe --tags --always --abbrev=9 "$SHA")}"
PKG="micromidp-$VERSION-$CONFIG"

WORK="${RELEASE_WORK:-$HERE/build/release}/$SHORT-$CONFIG"
SRC="$WORK/src"

echo "== $PKG  (commit $SHA)"

#
# The worktree. Removed and made again every time: this directory is ours, and a leftover
# one is exactly the stale state the worktree exists to avoid.
#
if [ -e "$SRC" ]; then
    git -C "$HERE" worktree remove --force "$SRC" 2>/dev/null || rm -rf "$SRC"
    git -C "$HERE" worktree prune
fi
rm -rf "$WORK"
mkdir -p "$WORK"
git -C "$HERE" worktree add --detach "$SRC" "$SHA" >/dev/null

export JDK8
if [ "$TARGET" != libretro ]; then
    # The Linux stack chooses its own directories inside the worktree (scripts/lib/linux-config.mk),
    # and scripts/build-content.sh finds them there when these are unset.
    export CLDC_BUILD="$WORK/cldc"
    export MIDP_BUILD="$WORK/midp"
fi

LOG="$WORK/build.log"
step() {
    echo "-- $1"
    shift
    if ! env "${BUILD_ENV[@]}" "$@" >>"$LOG" 2>&1; then
        echo "FAILED: $*  (log: $LOG)" >&2
        tail -30 "$LOG" >&2
        exit 1
    fi
}
: >"$LOG"

# The content build writes every jar it can and names them in out/apps.txt, which is what
# the firmware installs. Rewrite it to exactly this configuration's list, in its order.
select_apps() {
    local j
    : >"$SRC/out/apps.txt"
    for j in "${APPS[@]}"; do
        [ -f "$SRC/out/$j" ] || { echo "the content build did not produce $j" >&2; exit 1; }
        echo "$j" >>"$SRC/out/apps.txt"
    done
}

# Runs a command in the ESP-IDF container, with the worktree at /work. The CLDC and MIDP
# build directories go in at their own paths, as scripts/build-phoneme-esp32s3.sh mounts
# them: compile_commands.json names them that way.
idf() {
    docker run --rm -v "$SRC:/work" -v "$HERE/scripts/lib:/probe:ro" -v "$WORK:/pkg" \
        -v "$CLDC_BUILD:$CLDC_BUILD:ro" -v "$MIDP_BUILD:$MIDP_BUILD:ro" \
        -u "$(id -u):$(id -g)" -e HOME=/tmp -w /work "$IDF_IMAGE" \
        bash -c ". \$IDF_PATH/export.sh >/dev/null 2>&1 && $1"
}

EFFECTIVE="$WORK/effective.txt"
case "$TARGET" in
    rp2350)
        git clone --quiet --depth 1 --branch "$LITTLEFS_TAG" "$LITTLEFS_URL" "$SRC/vendor/littlefs" 2>/dev/null ||
            git clone --quiet --branch "$LITTLEFS_TAG" "$LITTLEFS_URL" "$SRC/vendor/littlefs"
        export PICO_SDK_PATH
        export JAVACALL_OUT="$SRC/build-javacall-rp2350"
        export CLDC_DIST_DIR="$CLDC_BUILD/javacall_rp2350/dist"
        # CMake 3.17+ takes this from the environment; the probe below reads the result.
        export CMAKE_EXPORT_COMPILE_COMMANDS=ON
        step "phoneME stack"  "$SRC/scripts/build-phoneme-rp2350.sh"
        step "firmware"       "$SRC/scripts/build-rp2350.sh"
        step "content"        "$SRC/scripts/build-content.sh"
        select_apps
        if [ -f "$SRC/scripts/export-image-kit.py" ]; then
            export VKVM_IMAGE_KIT="$WORK/image-kit"
        fi
        step "image"          "$SRC/scripts/make-rp2350-image.sh" "$SRC/out/${APPS[0]}"
        BUILD="$SRC/build/rp2350-$BOARD"
        IMAGE_FILE="micromidp-$BOARD.uf2"
        IMAGE="$SRC/out/$IMAGE_FILE"
        ELF="$BUILD/micromidp.elf"
        for f in "$IMAGE" "$ELF" "$BUILD/compile_commands.json"; do
            [ -f "$f" ] || { echo "missing $f after the build" >&2; exit 1; }
        done
        python3 "$HERE/scripts/lib/probe-firmware.py" rp2350 "$BUILD/compile_commands.json" "$SRC" >"$EFFECTIVE"
        ;;
    esp32s3)
        step "phoneME stack"  env VKVM_STOP_AFTER_STACK=1 "$SRC/scripts/build-phoneme-esp32s3.sh" "$BOARD"
        step "content"        "$SRC/scripts/build-content.sh"
        select_apps
        step "firmware"       "$SRC/scripts/build-phoneme-esp32s3.sh" "$BOARD"
        IMAGE_FILE="micromidp-$BOARD.bin"
        IMAGE="$SRC/out/$IMAGE_FILE"
        step "image"          python3 "$SRC/scripts/make-esp32s3-image.py" "$SRC/targets/esp32s3/build" "$IMAGE"
        ELF="$SRC/targets/esp32s3/build/micromidp_esp32s3.elf"
        for f in "$IMAGE" "$ELF" "$SRC/targets/esp32s3/build/compile_commands.json"; do
            [ -f "$f" ] || { echo "missing $f after the build" >&2; exit 1; }
        done
        idf "python3 /probe/probe-firmware.py esp32s3 targets/esp32s3/build/compile_commands.json /work" \
            >"$EFFECTIVE.raw"
        # export.sh talks on stdout; keep only the probe's key=value lines.
        grep -E '^[a-z_]+=' "$EFFECTIVE.raw" >"$EFFECTIVE"
        ;;
    libretro)
        step "phoneME stack"  "$SRC/scripts/build-phoneme-linux.sh"
        step "core"           make -C "$SRC/targets/libretro" dynamic-frontend
        step "content"        "$SRC/scripts/build-content.sh"
        select_apps
        LINUX_OUT=$(env "${BUILD_ENV[@]}" make --no-print-directory -s -f "$SRC/scripts/lib/linux-config.mk" \
                        ROOT="$SRC" print-linux-config | sed -n 's/^LINUX_OUT\t//p')
        CORE_DIR=$(env "${BUILD_ENV[@]}" make --no-print-directory -s -C "$SRC/targets/libretro" print-config |
                       sed -n 's/^TARGET=//p' | xargs dirname)
        CORE="$CORE_DIR/micromidp_libretro.so"
        FRONTEND="$CORE_DIR/test_frontend_dynamic"
        MIDP_DATA="$LINUX_OUT/midp"
        IMAGE_FILE="cores/micromidp_libretro.so"
        ELF="$CORE"
        for f in "$CORE" "$FRONTEND" "$MIDP_DATA/bin/arm/jwc_properties.ini"; do
            [ -f "$f" ] || { echo "missing $f after the build" >&2; exit 1; }
        done
        {
            readelf -h "$CORE" | awk -F: '/Class:/ {gsub(/ /,"",$2); print "elf_class=" $2}
                                          /Machine:/ {sub(/^ +/,"",$2); print "elf_machine=" $2}
                                          /Type:/ {split($2,a," "); print "elf_type=" a[1]}'
            readelf -A "$CORE" | awk -F: '/Tag_CPU_arch:/ {gsub(/ /,"",$2); print "cpu_arch=" $2}
                                          /Tag_ABI_VFP_args:/ {sub(/^ +/,"",$2); print "vfp_args=" $2}'
        } >"$EFFECTIVE"
        #
        # The newest glibc symbol version each shipped binary needs, held to GLIBC_MAX. A core
        # linked against a newer C library than the target OS has fails at dlopen, on the Pi,
        # with a message about a version -- and a smoke run on the build host cannot show it,
        # because the build host has that library.
        #
        for bin in "$CORE" "$FRONTEND"; do
            need=$(readelf -V "$bin" | grep -o 'GLIBC_[0-9.]*' | sed 's/GLIBC_//' | sort -V | tail -1)
            if [ "$(printf '%s\n%s\n' "$need" "$GLIBC_MAX" | sort -V | tail -1)" != "$GLIBC_MAX" ]; then
                echo "$(basename "$bin") needs GLIBC_$need; the package promises $GLIBC_MAX." >&2
                readelf -V "$bin" | grep -o 'GLIBC_[0-9.]*' | sort -uV | tr '\n' ' ' >&2; echo >&2
                echo "Build it against an older sysroot: docker/linux-sbc-build (docs/RELEASE.md)." >&2
                exit 1
            fi
            echo "glibc_needs.$(basename "$bin")=GLIBC_$need" >>"$EFFECTIVE"
        done
        ;;
esac

#
# Read back what the firmware holds, and hold it to the configuration.
#
if ! python3 - "$EFFECTIVE" "${EXPECT[@]}" <<'EOF'
import sys
got = dict(l.rstrip("\n").split("=", 1) for l in open(sys.argv[1]) if "=" in l)
bad = []
for want in sys.argv[2:]:
    k, v = want.split("=", 1)
    if got.get(k) != v:
        bad.append(f"  {k}: configuration says {v!r}, firmware holds {got.get(k)!r}")
if bad:
    print("the firmware does not match the configuration:", *bad, sep="\n", file=sys.stderr)
    sys.exit(1)
EOF
then
    exit 1
fi
if [ "$TARGET" = rp2350 ] || [ "$TARGET" = esp32s3 ]; then
    # The same spelling the firmware's build uses -- targets/rp2350/CMakeLists.txt, and
    # scripts/build-phoneme-esp32s3.sh for ESP32-S3 -- so "-dirty" cannot hide in a prefix.
    want_rev=$(git -C "$SRC" rev-parse --short HEAD)
    if ! grep -qx "rev=$want_rev" "$EFFECTIVE"; then
        echo "the firmware names source '$(sed -n 's/^rev=//p' "$EFFECTIVE")', not $want_rev" >&2
        exit 1
    fi
fi
# A build that writes into tracked files is a build whose next run starts from different source.
if [ -n "$(git -C "$SRC" status --porcelain --untracked-files=no)" ]; then
    echo "the build modified tracked files:" >&2
    git -C "$SRC" status --short --untracked-files=no >&2
    exit 1
fi

#
# The package.
#
STAGE="$WORK/$PKG"
mkdir -p "$STAGE/LICENSES/phoneME"
if [ "$TARGET" = libretro ]; then
    # The layout RetroArch's own directories expect; docs/LINUX-SBC.md maps each to its setting.
    mkdir -p "$STAGE/cores" "$STAGE/info" "$STAGE/system/micromidp" "$STAGE/samples" "$STAGE/tools"
    cp "$CORE" "$STAGE/cores/"
    cp "$SRC/targets/libretro/micromidp_libretro.info" "$STAGE/info/"
    cp -a "$MIDP_DATA/lib" "$MIDP_DATA/appdb" "$STAGE/system/micromidp/"
    cp "$MIDP_DATA/bin/arm/jwc_properties.ini" "$SRC/targets/libretro/system/manager.jad" \
       "$STAGE/system/micromidp/lib/"
    cp "$FRONTEND" "$STAGE/tools/"
    install -m 755 "$SRC/targets/libretro/linux-sbc/run.sh" "$STAGE/run.sh"
    for j in "${APPS[@]}"; do cp "$SRC/out/$j" "$STAGE/samples/"; done
else
    cp "$IMAGE" "$STAGE/"
    for j in "${APPS[@]}"; do cp "$SRC/out/$j" "$STAGE/"; done
fi
cp "$SRC/LICENSE"  "$STAGE/LICENSES/micromidp-GPL-2.0.txt"
cp "$SRC"/legal/*  "$STAGE/LICENSES/phoneME/"
GAME_LICENSE_NOTICE=''
if [ -f "$SRC/games/planet-jump/LICENSE" ]; then
    cp "$SRC/games/planet-jump/LICENSE" "$STAGE/LICENSES/PlanetJump-MIT.txt"
    GAME_LICENSE_NOTICE="The PlanetJump game source is licensed under the MIT License (LICENSES/PlanetJump-MIT.txt), Copyright (c) 2026 ohayoyogi."
fi
if [ -f "$SRC/content/StarRaidMIDlet.LICENSE" ]; then
    cp "$SRC/content/StarRaidMIDlet.LICENSE" "$STAGE/LICENSES/StarRaid-MIT.txt"
    if [ -n "$GAME_LICENSE_NOTICE" ]; then
        GAME_LICENSE_NOTICE="$GAME_LICENSE_NOTICE The StarRaid game source is also licensed under the MIT License (LICENSES/StarRaid-MIT.txt), Copyright (c) 2026 ohayoyogi."
    else
        GAME_LICENSE_NOTICE="The StarRaid game source is licensed under the MIT License (LICENSES/StarRaid-MIT.txt), Copyright (c) 2026 ohayoyogi."
    fi
fi
commit_date=$(git -C "$HERE" show -s --format=%cI "$SHA")

case "$TARGET" in
    rp2350)
        if [ -d "$WORK/image-kit" ]; then
            cp -a "$WORK/image-kit" "$STAGE/image-kit"
        fi
        cp "$SRC/vendor/littlefs/LICENSE.md"    "$STAGE/LICENSES/littlefs-BSD-3-Clause.md"
        cp "$PICO_SDK_PATH/LICENSE.TXT"         "$STAGE/LICENSES/pico-sdk-BSD-3-Clause.txt"
        cp "$PICO_SDK_PATH/lib/tinyusb/LICENSE" "$STAGE/LICENSES/tinyusb-MIT.txt"
        sdk_rev=$(git -C "$PICO_SDK_PATH" describe --tags --always --dirty 2>/dev/null || echo unknown)
        tusb_rev=$(git -C "$PICO_SDK_PATH/lib/tinyusb" describe --tags --always --dirty 2>/dev/null || echo unknown)
        lfs_rev=$(git -C "$SRC/vendor/littlefs" rev-parse --short=9 HEAD)
        elf_size=$(arm-none-eabi-size "$ELF" | awk 'NR==2 {print "text=" $1 " data=" $2 " bss=" $3}')
        DEPS=(
            "toolchain.gcc=$(arm-none-eabi-gcc --version | head -1)"
            "toolchain.cmake=$(cmake --version | head -1)"
            "dep.pico-sdk=$sdk_rev"
            "dep.tinyusb=$tusb_rev"
            "dep.littlefs=$LITTLEFS_TAG ($lfs_rev)"
        )
        SOURCE_DEPS="using pico-sdk $sdk_rev and littlefs $LITTLEFS_TAG, both under the BSD 3-clause licence,
with TinyUSB (MIT) from the pico-sdk. Their licences are in LICENSES/."
        SOURCE_ENV="JDK8=... PICO_SDK_PATH=..."
        ;;
    esp32s3)
        idf "mkdir -p /pkg/esp-idf && cp \$IDF_PATH/LICENSE /pkg/esp-idf/LICENSE.txt &&
             cp \$IDF_PATH/docs/en/COPYRIGHT.rst /pkg/esp-idf/COPYRIGHT.rst &&
             { echo idf=\$(git -C \$IDF_PATH describe --tags --always 2>/dev/null || echo unknown);
               echo gcc=\$(xtensa-esp32s3-elf-gcc --version | head -1);
               xtensa-esp32s3-elf-size /work/targets/esp32s3/build/micromidp_esp32s3.elf |
                   awk 'NR==2 {print \"size=text=\" \$1 \" data=\" \$2 \" bss=\" \$3}'; } > /pkg/idf-info.txt" >/dev/null
        mkdir -p "$STAGE/LICENSES/esp-idf"
        cp "$WORK/esp-idf/LICENSE.txt" "$WORK/esp-idf/COPYRIGHT.rst" "$STAGE/LICENSES/esp-idf/"
        # microMIDP: only newer source revisions export a kit. Use that build's exact
        # SPIFFS generator and configuration, including its upstream license.
        if [ -f "$SRC/scripts/export-image-kit.py" ]; then
            idf "cp \$IDF_PATH/components/spiffs/spiffsgen.py /pkg/esp-idf/spiffsgen.py"
            uv run --python 3.12 --no-project --no-build "$SRC/scripts/export-image-kit.py" \
                --target esp32s3 --output "$STAGE/image-kit" --board "$BOARD" --boot-mode ams \
                --filesystem-root "$SRC/targets/esp32s3/storage" \
                --build "$SRC/targets/esp32s3/build" --sdkconfig "$SRC/targets/esp32s3/sdkconfig" \
                --spiffsgen "$WORK/esp-idf/spiffsgen.py" --idf-license "$WORK/esp-idf/LICENSE.txt" \
                --idf-version "$(sed -n 's/^idf=//p' "$WORK/idf-info.txt")"
        fi
        idf_rev=$(sed -n 's/^idf=//p' "$WORK/idf-info.txt")
        elf_size=$(sed -n 's/^size=//p' "$WORK/idf-info.txt")
        DEPS=(
            "toolchain.gcc=$(sed -n 's/^gcc=//p' "$WORK/idf-info.txt")"
            "toolchain.image=$IDF_IMAGE"
            "dep.esp-idf=$idf_rev"
            "redistribute=no (ESP-IDF is Apache-2.0; see docs/RELEASE.md)"
        )
        SOURCE_DEPS="using ESP-IDF $idf_rev ($IDF_IMAGE). ESP-IDF's own code is under the Apache
License 2.0 (LICENSES/esp-idf/); its components' licences are listed in COPYRIGHT.rst.

THIS PACKAGE IS FOR VERIFYING THE BUILD AND IS NOT A RELEASE. Do not redistribute it: the
Apache License 2.0 is not compatible with the GPL version 2. Build it from source instead."
        SOURCE_ENV="JDK8=..."
        ;;
    libretro)
        gcc_prefix=$(cat "$LINUX_OUT/compiler-prefix" 2>/dev/null || true)
        elf_size="$(stat -c%s "$CORE") bytes"
        DEPS=(
            "toolchain.gcc=$("${gcc_prefix}gcc" --version | head -1)"
            "runtime.needs=32-bit ARM (armhf) userland with glibc >= $GLIBC_MAX, and a 32-bit RetroArch"
            "runtime.libs=$(readelf -d "$CORE" | sed -n 's/.*Shared library: \[\(.*\)\]/\1/p' | tr '\n' ' ')"
        )
        SOURCE_DEPS="It links dynamically against the system's C and C++ runtime (glibc, libstdc++),
which are not included."
        SOURCE_ENV="JDK8=..."
        ;;
esac

if [ -f "$STAGE/image-kit/image.json" ]; then
    # Exercise the consumer command against this build's real JAR and exported kit.
    step "custom image kit" uv run --python 3.12 --no-build "$STAGE/image-kit/tools/make-image.py" \
        --base "$STAGE/image-kit" --jar "$SRC/out/${APPS[0]}" \
        --output "$WORK/custom-image-smoke.${IMAGE_FILE##*.}"
fi

{
    echo "# micromidp package manifest. key=value; the effective.* values were read from the"
    echo "# firmware's own sources with its own build flags, not from what was requested."
    echo "package=$PKG"
    echo "version=$VERSION"
    echo "config=$CONFIG"
    echo "source.commit=$SHA"
    echo "source.date=$commit_date"
    echo "source.url=$REPO_URL/tree/$SHA"
    echo "built.at=$(date -u +%Y-%m-%dT%H:%M:%SZ)"
    echo "built.host=$(uname -sm)"
    sed 's/^/effective./' "$EFFECTIVE"
    echo "firmware.file=$IMAGE_FILE"
    echo "firmware.elf=$elf_size"
    for j in "${APPS[@]}"; do
        jar="$STAGE/$j"; [ -f "$jar" ] || jar="$STAGE/samples/$j"
        name=$(unzip -p "$jar" META-INF/MANIFEST.MF | sed -n 's/^MIDlet-Name: *//p' | tr -d '\r')
        ver=$(unzip -p "$jar" META-INF/MANIFEST.MF | sed -n 's/^MIDlet-Version: *//p' | tr -d '\r')
        echo "midlet.$j=$name $ver"
    done
    echo "toolchain.jdk8=$("$JDK8/bin/java" -version 2>&1 | head -1)"
    printf '%s\n' "${DEPS[@]}"
} >"$STAGE/MANIFEST.txt"

cat >"$STAGE/SOURCE.txt" <<EOF
The firmware in this package is built from micromidp, which includes phoneME, under the
GNU General Public License version 2 (LICENSES/micromidp-GPL-2.0.txt).

The complete corresponding source is the commit this package names:

  $REPO_URL/tree/$SHA

and is reproduced with:

  $SOURCE_ENV scripts/package-release.sh --rev $SHA $CONFIG

$SOURCE_DEPS

$GAME_LICENSE_NOTICE
EOF

sed -e "s|@PKG@|$PKG|g" -e "s|@SHA@|$SHA|g" -e "s|@IMAGE@|$IMAGE_FILE|g" \
    -e "s|@SETUP@|$REPO_URL/blob/$SHA/$SETUP_DOC|g" -e "s|@JAR@|${APPS[0]}|g" \
    "$HERE/scripts/release/README-$CONFIG.txt" >"$STAGE/README.txt"

( cd "$STAGE" && find . -type f ! -name SHA256SUMS | LC_ALL=C sort | sed 's|^\./||' |
    xargs sha256sum >SHA256SUMS )

mkdir -p "$OUT"
commit_epoch=$(git -C "$HERE" show -s --format=%ct "$SHA")

if [ "$TARGET" = libretro ]; then
    #
    # Load the packaged core the way RetroArch does -- dlopen from the package's own
    # directories, nothing from the build tree -- and run PlanetJump.
    #
    # WHAT COUNTS AS RUNNING. Changing frames do not: the core draws an animated loading
    # screen in every state, including the one it enters when the system data is missing or
    # the jar will not install, and the frontend returns 0 either way. The signal is the
    # core's own "[micromidp] BOOT ... to the first MIDlet frame", logged only when the
    # MIDlet itself has drawn -- with no error logged and no "the MIDlet exited" after it.
    #
    # AND THE CHECK IS CHECKED. Two packages that must not run -- one without its system
    # data, one with a truncated jar -- go through the same function first, and if either
    # passes, the check cannot tell a broken package from a working one and nothing ships.
    #
    smoke() {    # <package dir> <jar> <log>; 0 = the MIDlet drew
        local pkg="$1" jar="$2" log="$3" save
        save=$(mktemp -d "$WORK/save.XXXX")
        VITAKVM_SAVE_DIR="$save" "$pkg/tools/test_frontend_dynamic" \
            "$pkg/cores/micromidp_libretro.so" "$pkg/system" "$jar" 600 >"$log" 2>&1 || return 1
        grep -q '\[micromidp\] BOOT .* to the first MIDlet frame' "$log" || return 1
        ! grep -q '^\[core ERROR\]' "$log" || return 1
        ! grep -q '\[micromidp\] the MIDlet exited' "$log" || return 1
    }
    SMOKE="$WORK/smoke"
    rm -rf "$SMOKE" && mkdir -p "$SMOKE"
    cp -a "$STAGE" "$SMOKE/no-system" && rm -rf "$SMOKE/no-system/system/micromidp"
    if smoke "$SMOKE/no-system" "$SMOKE/no-system/samples/${APPS[0]}" "$WORK/smoke-no-system.log"; then
        echo "the smoke check passed a package with no system data (log: $WORK/smoke-no-system.log)" >&2
        exit 1
    fi
    cp -a "$STAGE" "$SMOKE/bad-jar"
    head -c 2000 "$STAGE/samples/${APPS[0]}" >"$SMOKE/bad-jar/samples/${APPS[0]}"
    if smoke "$SMOKE/bad-jar" "$SMOKE/bad-jar/samples/${APPS[0]}" "$WORK/smoke-bad-jar.log"; then
        echo "the smoke check passed a truncated jar (log: $WORK/smoke-bad-jar.log)" >&2
        exit 1
    fi
    echo "smoke: rejects a package without system data, and a truncated jar"
    cp -a "$STAGE" "$SMOKE/pkg"
    if ! smoke "$SMOKE/pkg" "$SMOKE/pkg/samples/${APPS[0]}" "$WORK/smoke.log"; then
        echo "the packaged core did not get ${APPS[0]} to draw (log: $WORK/smoke.log)" >&2
        grep -E '^\[core (ERROR|WARN )\]|\[micromidp\]|^\[FE\]' "$WORK/smoke.log" | tail -20 >&2
        exit 1
    fi
    boot=$(sed -n 's/.*\[micromidp\] BOOT \([0-9]*\) ms to the first MIDlet frame.*/\1/p' "$WORK/smoke.log" | head -1)
    distinct=$(sed -n 's/^\[FE\] distinct frames *: *//p' "$WORK/smoke.log")
    echo "smoke: ${APPS[0]} drew its first frame after $boot ms; $distinct distinct frames in 600"
    {
        echo "smoke.${APPS[0]}=first MIDlet frame after $boot ms, $distinct distinct frames in 600, dlopen from the package"
        echo "smoke.negative=rejected: no system data; truncated jar"
    } >>"$STAGE/MANIFEST.txt"
    ( cd "$STAGE" && find . -type f ! -name SHA256SUMS | LC_ALL=C sort | sed 's|^\./||' |
        xargs sha256sum >SHA256SUMS )
    ARCHIVE="$PKG.tar.gz"
    rm -f "$OUT/$ARCHIVE" "$OUT/$ARCHIVE.sha256"
    # Sorted, owned by nobody in particular, and stamped with the commit time, for the same
    # reason as the zip below.
    tar -C "$WORK" --sort=name --mtime="@$commit_epoch" --owner=0 --group=0 --numeric-owner \
        -cf - "$PKG" | gzip -n >"$OUT/$ARCHIVE"
    ( cd "$OUT" && sha256sum "$ARCHIVE" >"$ARCHIVE.sha256" )
    git -C "$HERE" worktree remove --force "$SRC"
    echo
    grep -v '^#' "$STAGE/MANIFEST.txt"
    echo
    echo "package: $OUT/$ARCHIVE"
    cat "$OUT/$ARCHIVE.sha256"
    exit 0
fi

rm -f "$OUT/$PKG.zip" "$OUT/$PKG.zip.sha256"
# Entries sorted and stamped with the commit time, so that the archive differs between two
# builds of one commit only where the files themselves do.
# The commit time as seconds, not as text: git spells UTC as "Z", which Python before 3.11
# cannot parse (Ubuntu 22.04, where the ESP32-S3 job runs, has 3.10).
python3 - "$STAGE" "$OUT/$PKG.zip" "$(git -C "$HERE" show -s --format=%ct "$SHA")" <<'EOF'
import os, sys, zipfile, time
stage, dest = sys.argv[1], sys.argv[2]
root = os.path.basename(stage)
stamp = time.gmtime(int(sys.argv[3]))[:6]
with zipfile.ZipFile(dest, "w", zipfile.ZIP_DEFLATED) as z:
    for dirpath, dirs, files in os.walk(stage):
        dirs.sort()
        for name in sorted(files):
            path = os.path.join(dirpath, name)
            info = zipfile.ZipInfo(os.path.join(root, os.path.relpath(path, stage)), stamp)
            info.compress_type = zipfile.ZIP_DEFLATED
            info.external_attr = 0o644 << 16
            with open(path, "rb") as f:
                z.writestr(info, f.read())
EOF
( cd "$OUT" && sha256sum "$PKG.zip" >"$PKG.zip.sha256" )

# Kept when anything above failed, for looking at; removed once it has produced a package.
git -C "$HERE" worktree remove --force "$SRC"

echo
grep -v '^#' "$STAGE/MANIFEST.txt"
echo
echo "package: $OUT/$PKG.zip"
cat "$OUT/$PKG.zip.sha256"
