#!/usr/bin/env bash
#
# The container that turns .java into a MIDlet this project can run.
#
# Separate from the firmware build because it needs almost none of it. Firmware wants a
# 32-bit code generator running on the build host, two vendor SDKs and half an hour; a
# MIDlet wants javac 8, the preverifier and two class zips. See docker/midlet/Dockerfile.
#
# THE TWO ZIPS COME FROM A phoneME BUILD and are the only reason this is not a one-liner.
# They are javac output -- the CLDC and MIDP class libraries -- so any target's build
# produces the same ones. Prefer scripts/build-phoneme-linux.sh; an existing RP2350 build
# remains a fallback for the class-library-only image.
#
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"

IMAGE="${IMAGE:-micromidp/midlet:latest}"
CLDC_BUILD_OVERRIDE="${CLDC_BUILD:-}"
MIDP_BUILD_OVERRIDE="${MIDP_BUILD:-}"
CLDC_BUILD="${CLDC_BUILD:-/tmp/build-cldc-rp2350}"
MIDP_BUILD="${MIDP_BUILD:-/tmp/build-midp-rp2350}"

# Ask the same architecture/path table used by the Linux stack and libretro frontend.
# This avoids staging through compatibility links or target-specific build directories.
LINUX_CONFIG=$(make --no-print-directory -s -f "$HERE/scripts/lib/libretro-config.mk" \
    ROOT="$HERE" print-linux-config)
linux_config_value() {
    local wanted="$1" key value
    while IFS=$'\t' read -r key value; do
        if [ "$key" = "$wanted" ]; then
            printf '%s\n' "$value"
            return 0
        fi
    done <<< "$LINUX_CONFIG"
    echo "missing $wanted in Linux build configuration" >&2
    return 1
}

LINUX_ARCH=$(linux_config_value LINUX_ARCH)
RUNNER_CPU=$(linux_config_value RUNNER_CPU)
LINUX_CLDC_ZIP="$(linux_config_value CLDC_DIST_DIR)/lib/cldc_classes.zip"
LINUX_MIDP_OUT=$(linux_config_value MIDP_OUTPUT_DIR)
LINUX_MIDP_ZIP="$LINUX_MIDP_OUT/classes.zip"

LIBRETRO_BUILD_ROOT="${LIBRETRO_BUILD_ROOT:-$HERE/build/libretro}"
case "$LIBRETRO_BUILD_ROOT" in
    /*) ;;
    *) LIBRETRO_BUILD_ROOT="$HERE/$LIBRETRO_BUILD_ROOT" ;;
esac
RUNNER="${RUNNER:-$LIBRETRO_BUILD_ROOT/$LINUX_ARCH/test_frontend_pme}"

find_cldc_zip() {
    local candidate
    for candidate in "$1"/javacall_*/dist/lib/cldc_classes.zip; do
        if [ -f "$candidate" ]; then
            printf '%s\n' "$candidate"
            return 0
        fi
    done
    return 1
}

if [ -z "${CLDC_ZIP:-}" ]; then
    if [ -n "$CLDC_BUILD_OVERRIDE" ]; then
        CLDC_ZIP=$(find_cldc_zip "$CLDC_BUILD" || true)
    elif [ -f "$LINUX_CLDC_ZIP" ]; then
        CLDC_ZIP="$LINUX_CLDC_ZIP"
    else
        CLDC_ZIP=$(find_cldc_zip "$CLDC_BUILD" || true)
    fi
fi
if [ -z "${MIDP_ZIP:-}" ]; then
    if [ -n "$MIDP_BUILD_OVERRIDE" ]; then
        MIDP_ZIP="$MIDP_BUILD/classes.zip"
    elif [ -f "$LINUX_MIDP_ZIP" ]; then
        MIDP_ZIP="$LINUX_MIDP_ZIP"
    else
        MIDP_ZIP="$MIDP_BUILD/classes.zip"
    fi
fi

case "${1:-}" in
    --print-config)
        printf '%s\t%s\n' \
            LINUX_ARCH "$LINUX_ARCH" \
            RUNNER_CPU "$RUNNER_CPU" \
            CLDC_ZIP "$CLDC_ZIP" \
            MIDP_ZIP "$MIDP_ZIP" \
            MIDP_OUTPUT_DIR "$LINUX_MIDP_OUT" \
            RUNNER "$RUNNER"
        exit 0
        ;;
    '') ;;
    *) echo "usage: $0 [--print-config]" >&2; exit 2 ;;
esac

for f in "$CLDC_ZIP" "$MIDP_ZIP"; do
    if [ ! -f "${f:-}" ]; then
        echo "missing ${f:-cldc_classes.zip}" >&2
        echo "run scripts/build-phoneme-linux.sh or scripts/build-phoneme-rp2350.sh first" >&2
        exit 1
    fi
done

#
# A context with only what the image needs, rather than the whole tree.
#
# The full repository is 200MB+ and Docker would send all of it. The preverifier source is
# 1.8MB of it and is the only part the image builds.
#
CTX=$(mktemp -d); trap 'rm -rf "$CTX"' EXIT
mkdir -p "$CTX/lib"
cp -r "$HERE/preverifier" "$CTX/preverifier"
rm -rf "$CTX/preverifier/build/linux"/*.o "$CTX/preverifier/build/linux/preverify"
cp "$CLDC_ZIP" "$CTX/lib/cldc_classes.zip"
cp "$MIDP_ZIP" "$CTX/lib/midp_classes.zip"
cp "$HERE/docker/midlet/Dockerfile" "$HERE/docker/midlet/midletc" \
   "$HERE/docker/midlet/midletrun" "$CTX/"

#
# The runner, so that "does it work" has an answer inside the container.
#
# This is what a coding agent needs and a person does not: a person looks at a board, an
# agent needs a number it can read and a picture it can open. Without this the image can
# build a jar it has no way to judge.
#
# ARCHITECTURE-TIED, unlike the preverifier. test_frontend_pme is the libretro core linked
# against MIDP and CLDC, and rebuilding those inside the image would mean the whole phoneME
# build -- half an hour and a cross toolchain -- to save copying one 2MB binary. So it is
# staged like the class zips, and RUN_ARCH records what it turned out to be.
#
if [ -f "$RUNNER" ]; then
    mkdir -p "$CTX/run"
    cp "$RUNNER" "$CTX/run/test_frontend_pme"
    # The MIDP system directory it reads: lib/ for the properties and the class library,
    # appdb/ for the application manager's icons. About 800KB together.
    for d in lib appdb; do
        if [ ! -d "$LINUX_MIDP_OUT/$d" ]; then
            echo "runner: missing $LINUX_MIDP_OUT/$d" >&2
            echo "build the matching Linux phoneME stack before staging its runner" >&2
            exit 1
        fi
        cp -r "$LINUX_MIDP_OUT/$d" "$CTX/run/"
    done
    #
    # jwc_properties.ini, WITHOUT which the VM stops before it starts:
    #
    #     Error: Unable to open the dynamic properties file.
    #
    # It does not live in lib/ with the rest -- it is beside the binaries -- so copying
    # lib/ wholesale misses it. Not silenced with || true this time: the first attempt was,
    # and the image shipped a runner that could not run anything.
    #
    PROPS="$LINUX_MIDP_OUT/bin/$RUNNER_CPU/jwc_properties.ini"
    if [ -f "$PROPS" ]; then
        cp "$PROPS" "$CTX/run/lib/"
    else
        echo "runner: jwc_properties.ini not found -- the runner will fail at startup" >&2
        exit 1
    fi
    # armhf, and this host is not: the loader and three libraries have to come along.
    for f in /lib/ld-linux-armhf.so.3 /usr/lib/arm-linux-gnueabihf/libc.so.6 \
             /usr/lib/arm-linux-gnueabihf/libm.so.6 /usr/lib/arm-linux-gnueabihf/libpthread.so.0; do
        [ -f "$f" ] && { mkdir -p "$CTX/run/armhf"; cp "$f" "$CTX/run/armhf/"; }
    done
    echo "runner: staged ($(du -sh "$CTX/run" | cut -f1))"
else
    echo "runner: NOT staged -- $RUNNER is missing, so the image builds jars it cannot run"
    echo "        (cd targets/libretro && make frontend)"
    mkdir -p "$CTX/run"
fi

echo "context: $(du -sh "$CTX" | cut -f1)"
docker build -t "$IMAGE" "$CTX"

cat <<NOTE

built $IMAGE

  cd <your midlet sources>
  docker run --rm --user "\$(id -u):\$(id -g)" -v "\$PWD:/work" $IMAGE MyGame

writes /work/out/MyGame.jar. Put it in samples/prebuilt/ and scripts/build-content.sh
ships it to the board, or install it from the application manager.
NOTE
