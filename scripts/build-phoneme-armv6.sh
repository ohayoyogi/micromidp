#!/usr/bin/env bash
#
# Build the Linux stack for ARMv6 -- the first-generation Raspberry Pi and the Pi Zero.
#
#   scripts/build-phoneme-armv6.sh
#
# WHAT IS DIFFERENT FROM scripts/build-phoneme-linux.sh: the container, and nothing else.
# This script runs that one inside a Raspberry Pi OS userland, where the compiler already
# named arm-linux-gnueabihf-gcc defaults to -march=armv6+fp. There is no armv6 case in
# scripts/lib/linux-config.mk and there does not need to be.
#
# WHY NOT JUST FLAGS. "armhf" is an ABI, not a CPU floor. Debian's armhf libc reports
# Tag_CPU_arch: v7, so compiling our own objects for v6 is not enough -- measured, all 203
# objects in libjvm.a came out v6KZ and the linked runMidlet still came out v7, because the
# libc it linked against was v7. Only a v6 userland fixes that, and that is what the image
# is. See docker/armv6.Dockerfile.
#
# OUTPUT GOES SOMEWHERE ELSE, deliberately: build/armv6/ rather than build/linux/armhf/.
# Both are "armhf" by ABI and their objects are not interchangeable, so one tree would mean
# a library with v6 and v7 objects in it -- which links, and then fails in ways that look
# like anything but the cause. That is the failure scripts/lib/build-guard.sh exists for.
#
# NOT A CLAIM THAT ARMv6 IS SUPPORTED. This produces binaries whose every part is ARMv6;
# it says nothing about whether a 700 MHz single core with 256 MB is fast enough to be
# worth using. That needs the hardware. See #62.
#
set -euo pipefail

ROOT="${MICROMIDP_ROOT:-$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)}"
ROOT=$(cd "$ROOT" && pwd)

IMAGE="${MICROMIDP_ARMV6_IMAGE:-micromidp-armv6}"
OUT_ROOT="${ARMV6_BUILD_ROOT:-build/armv6}"

. "$ROOT/scripts/lib/build-guard.sh"

[ "$(uname -s)" = Linux ] || { echo 'This script requires Linux.' >&2; exit 1; }
command -v docker >/dev/null 2>&1 || { echo 'docker is required.' >&2; exit 1; }

#
# Build the image every time; docker's layer cache makes an unchanged one take a second.
#
# It used to be built only when no image of this name existed, so a Dockerfile change --
# bullseye to bookworm, say -- never reached anyone who had built it once, and they kept
# producing binaries for the old userland without a word. The recipe is in the repository
# precisely so that "which toolchain produced this" is answerable; that only holds if the
# image in use is the one the recipe describes.
#
echo "=== image $IMAGE (docker/armv6.Dockerfile) ==="
docker build -q -t "$IMAGE" -f "$ROOT/docker/armv6.Dockerfile" "$ROOT/docker" >/dev/null

#
# An arm64 host runs this natively; anything else needs binfmt and will crawl. Say so
# rather than letting someone conclude the build has hung.
#
case "$(uname -m)" in
    aarch64|arm64|armv7l|armv8l|armv6l) ;;
    *)
        echo "warning: $(uname -m) cannot execute ARM natively. This needs binfmt_misc" >&2
        echo "         and qemu-arm-static, and it will be very slow." >&2
        ;;
esac

vkvm_docker_deterministic_init "$IMAGE"

echo "=== building the ARMv6 stack in $IMAGE ==="
docker run --rm "${VKVM_DOCKER_ASLR_FLAGS[@]}" \
    -v "$ROOT:/work" \
    -u "$(id -u):$(id -g)" -e HOME=/tmp \
    -w /work "$IMAGE" \
    ${VKVM_DOCKER_ASLR_PREFIX}bash -c "
        set -euo pipefail
        # RUNNER_ARCH=armhf, and the compiler behind that name here is the ARMv6 one.
        RUNNER_ARCH=armhf \
        LINUX_BUILD_ROOT='$OUT_ROOT' \
        JDK8=/opt/jdk8 \
            scripts/build-phoneme-linux.sh
    "

#
# The guard that makes this script worth having.
#
# Every failure mode of this arrangement ends the same way: a build that succeeds and
# produces ARMv7. A stale image, MICROMIDP_ARMV6_IMAGE pointing at the wrong thing, someone
# "simplifying" this to run on the host -- none of them produce an error, and the binary
# only fails on hardware nobody here has. So check the output rather than trusting the
# recipe.
#
RUNNER="$ROOT/$OUT_ROOT/armhf/midp/bin/arm/runMidlet"
[ -f "$RUNNER" ] || { echo "no runMidlet at $RUNNER" >&2; exit 1; }

arch=$(arm-linux-gnueabihf-readelf -A "$RUNNER" 2>/dev/null |
       sed -n 's/^ *Tag_CPU_arch: *//p' | head -1)
if [ -z "$arch" ]; then
    # readelf for this triplet is not installed on the host; ask the container instead.
    arch=$(docker run --rm -v "$ROOT:/work" -u "$(id -u):$(id -g)" "$IMAGE" \
               sh -c "readelf -A '/work/$OUT_ROOT/armhf/midp/bin/arm/runMidlet' |
                      sed -n 's/^ *Tag_CPU_arch: *//p' | head -1")
fi

case "$arch" in
    v6*)
        echo "built ARMv6 stack: $ROOT/$OUT_ROOT/armhf  (Tag_CPU_arch: $arch)"
        ;;
    *)
        echo "FAILED: the output is Tag_CPU_arch: ${arch:-unknown}, not v6." >&2
        echo "        The image is not a Raspberry Pi OS userland, or the build ran" >&2
        echo "        outside it. See docker/armv6.Dockerfile." >&2
        exit 1
        ;;
esac
