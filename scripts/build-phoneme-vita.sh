#!/usr/bin/env bash
#
# Build the whole phoneME stack, and this project's core, for the PS Vita.
#
#   javacall -> pcsl -> CLDC -> MIDP -> core
#
# Same order and the same sources as scripts/build-phoneme-linux.sh, which builds the
# Linux stack for armhf/i386. The Linux and Vita javacall configurations are selected explicitly, while the
# toolchain, CLDC configuration and libretro platform adapter are selected separately.
#
# THE ONE STRUCTURAL DIFFERENCE, and it is why this is a separate script:
#
#   the build's own tools have to RUN, and a Vita binary cannot.
#
# CLDC builds romgen and loopgen and then executes them to produce the ROM image, and MIDP
# runs preverify over its own classes. Those are host programs. So the host phase is built
# outside the container with the armhf toolchain -- this machine executes armhf natively --
# and only the target phase runs inside the VitaSDK container. The container is then given
# the host's armhf runtime so that the host tools it invokes can actually start; without
# that, romgen fails with "No such file or directory", which names the program rather than
# the missing loader.
set -euo pipefail

# Derived from this script, not baked in: a clone lands wherever the user put it.
ROOT="${MICROMIDP_ROOT:-$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)}"
PM="$ROOT"
JDK8="${JDK8:-/usr/lib/jvm/adoptopenjdk-8-hotspot-arm64}"
#
# The official VitaSDK image, pinned.
#
# It used to be `vitasdk-devcontainer`, an image with no recipe anywhere in this
# repository. It existed on one machine, dated 2023-02-08, and nobody else could build
# this target at all -- including CI. Worse, docs/SDK-RETRY.md in the predecessor project
# records "verified against the current SDK" and the SDK it verified against was that
# 2023 image.
#
# PINNED TO A DATED TAG rather than :latest, because a toolchain that changes underneath a
# build is the same problem in slower motion. 2026.08 is the release series; the date is
# the image build. Override with VITASDK_IMAGE to try a newer one -- that is how this one
# was chosen, and the two errors it surfaced are in the commit that introduced it.
#
IMAGE="${VITASDK_IMAGE:-vitasdk/vitasdk:2026.08-20260919}"

CLDC_BUILD=/tmp/build-cldc-vita
MIDP_BUILD=/tmp/build-midp-vita

if ! docker image inspect "$IMAGE" >/dev/null 2>&1; then
    echo "docker image '$IMAGE' is missing" >&2
    exit 1
fi

# The armhf runtime, mounted into the container so the host-built generators can run.
. "$ROOT/scripts/lib/build-guard.sh"
vkvm_reexec_deterministic "$0" "$@"
vkvm_docker_deterministic_init "$IMAGE"
#
# Rebuild from scratch when the flags change: make does not track them, and a
# library with objects compiled two ways links and then behaves differently every
# run. See scripts/lib/build-guard.sh.
#
vkvm_flag_guard "$PM/build-javacall-vita" "vita arm-vita-eabi-"
vkvm_flag_guard "$PM/build-pcsl-vita" "vita arm-vita-eabi-"
vkvm_flag_guard "$CLDC_BUILD" "vita arm-vita-eabi-"
vkvm_flag_guard "$MIDP_BUILD" "vita arm-vita-eabi-"

ARMHF_MOUNTS=(
    -v /lib/arm-linux-gnueabihf:/lib/arm-linux-gnueabihf:ro
    -v /usr/lib/arm-linux-gnueabihf:/usr/lib/arm-linux-gnueabihf:ro
    -v /lib/ld-linux-armhf.so.3:/lib/ld-linux-armhf.so.3:ro
)

vita() {
    # The build directories must be created by us, not by root inside the container --
    # docker creates missing mount points owned by root and the build then cannot write
    # into its own tree.
    mkdir -p "$CLDC_BUILD" "$MIDP_BUILD"
    docker run --rm "${VKVM_DOCKER_ASLR_FLAGS[@]}" \
        -v "$ROOT:/work" \
        -v "$CLDC_BUILD:$CLDC_BUILD" -v "$MIDP_BUILD:$MIDP_BUILD" \
        -v /usr/lib/jvm:/usr/lib/jvm:ro \
        "${ARMHF_MOUNTS[@]}" \
        -u "$(id -u):$(id -g)" -e HOME=/tmp \
        -e JDK_DIR="$JDK8" \
        -e JVMWorkSpace=/work/cldc -e JVMBuildSpace="$CLDC_BUILD" \
        -e PCSL_OUTPUT_DIR=/work/build-pcsl-vita \
        -e JAVACALL_OUTPUT_DIR=/work/build-javacall-vita \
        -e JAVACALL_DIR=/work/javacall \
        -e MICROMIDP_JAVACALL_DIR=/work/javacall \
        -e TOOLS_DIR=/work/tools \
        -e JVM_DIR=/work/cldc \
        -e CLDC_DIST_DIR="$CLDC_BUILD/javacall_vita/dist" \
        -e MIDP_OUTPUT_DIR="$MIDP_BUILD" \
        -e AR=arm-vita-eabi-ar -e RANLIB=arm-vita-eabi-ranlib \
        -w "$1" "$IMAGE" ${VKVM_DOCKER_ASLR_PREFIX}bash -c "export PATH=\$JDK_DIR/bin:/tmp/bin:\$PATH
            mkdir -p /tmp/bin
            cp /work/scripts/mergelib /tmp/bin/mergelib && chmod +x /tmp/bin/mergelib
            $2"
}

echo "=== 1/5 javacall (vita) ==="
vita /work/javacall/configuration/vita \
     "make GNU_TOOLS_BINDIR=arm-vita-eabi- SUBSYSTEM_EVENTS_MODULES=slave_mode"

echo
echo "=== 2/5 pcsl (vita) ==="
vita /work/pcsl \
     "make PCSL_PLATFORM=javacall_arm_gcc GNU_TOOLS_BINDIR=arm-vita-eabi- \
           NETWORK_MODULE=javacall FILE_MODULE=javacall"
ln -sfn javacall_arm "$PM/build-pcsl-vita/javacall_c"

echo
echo "=== 3/5 CLDC: host tools, then the Vita target ==="
# The generators, on the host. armhf so that the container can run them with the mounts
# above, and so that the word size matches the target -- a 64-bit romgen would need the
# CROSS_GENERATOR path and its own set of corrections.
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

( cd "$PM/cldc/build/javacall_vita" && \
  JVMWorkSpace="$PM/cldc" JVMBuildSpace="$CLDC_BUILD" \
  PCSL_OUTPUT_DIR="$PM/build-pcsl-vita" \
  JAVACALL_OUTPUT_DIR="$PM/build-javacall-vita" JDK_DIR="$JDK8" \
  make romgen ENABLE_PCSL=true NO_STATIC_LINK=true target_arch=aarch64 \
       GCC_PREFIX=arm-linux-gnueabihf- >/dev/null )

# The preverify the build installs predates this project's fixes. Overwritten every run
# rather than checked -- it has silently produced a stale binary eight times now.
cp "$("$ROOT/scripts/build-host-preverifier.sh")" \
   "$CLDC_BUILD/javacall_vita/dist/bin/preverify"

vita /work/cldc/build/javacall_vita \
     "make _product ENABLE_PCSL=true NO_STATIC_LINK=true GCC_PREFIX=arm-vita-eabi-"

echo
echo "=== 4/5 MIDP (vita) ==="
# runMidlet, the standalone executable, will fail to link: it wants -lnsl, which is Linux
# only. That is expected and harmless -- the core links libjvm.a directly and never builds
# an executable of its own -- so the failure is tolerated and the archive checked for
# instead.
vita /work/midp/build/javacall \
     "make JAVACALL_PLATFORM=linux_arm_gcc TARGET_CPU=arm HOST_CPU=arm USE_JSR_293=false \
           SUBSYSTEM_EVENTS_MODULES=slave_mode USE_DYNAMIC_PERMISSIONS=false \
           GNU_TOOLS_DIR=/usr/local/vitasdk GNU_TOOLS_BINDIR=arm-vita-eabi- || true"

if [ ! -f "$MIDP_BUILD/bin/arm/libjvm.a" ]; then
    echo "MIDP did not produce libjvm.a" >&2
    exit 1
fi

echo
echo "=== 5/5 core ==="
vita /work/targets/libretro "make platform=vita"

echo
ls -l "$ROOT/targets/libretro/micromidp_libretro_vita.a" "$MIDP_BUILD/bin/arm/libjvm.a"
