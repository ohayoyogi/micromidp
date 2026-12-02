#!/usr/bin/env bash
#
# Build the board's filesystem image and merge it with the program into one .uf2.
#
# One file, not two: the RP2350's boot ROM erases the whole flash before every UF2
# download when the part carries no partition table, so two separate downloads can never
# coexist -- whichever was written last is the only one that survives, measured both ways
# round. Appending the filesystem's blocks after the program's, in a single .uf2, has no
# such problem: the UF2 format is just a list of (address, 256 bytes) and a longer list is
# all this is.
#
# The offset and geometry must match src/lfs_flash.c. They are repeated rather than
# shared because the C side's copy sits among RP2350 register definitions; if they ever
# disagree the board mounts an image whose contents it cannot see.
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"

#
# The four things this and the firmware must agree on, taken from the firmware's own build.
#
# They used to be passed twice -- once to scripts/build-rp2350.sh and once to here -- with
# nothing checking that the two agreed. Both mistakes are quiet: a boot mode that differs
# gives the manager no icons, which surfaces as a NullPointerException from a class with
# nothing to do with icons; a flash size that differs gives littlefs a block count that
# does not match the image it mounts.
#
# So the build writes vkvm-image.env and this reads it. An explicit environment variable
# still wins, for the case of building an image for a firmware that is not in this tree.
#
BOARD="${VKVM_BOARD:-pico2}"
ENV_FILE="$HERE/build/rp2350-$BOARD/vkvm-image.env"
if [ -f "$ENV_FILE" ]; then
    # shellcheck disable=SC1090
    while IFS='=' read -r k v; do
        case "$k" in VKVM_*) eval ": \${$k:=\$v}"; export "$k" ;; esac
    done < "$ENV_FILE"
else
    echo "note: no $ENV_FILE -- falling back to the environment and to defaults" >&2
fi

# Flash addresses wrap at the real size, so getting this wrong does not fail -- it writes
# on top of the program.
FLASH_KB="${VKVM_FLASH_KB:-2048}"
FLASH_SIZE=$((FLASH_KB * 1024))
# Where the firmware's filesystem starts, which is also where its program has to stop. It
# used to be 0x150000 here and again in lfs_flash.c; it moved when JSR-135 made the program
# 165KB bigger than that boundary allowed, so it is a per-board number now and comes from
# the firmware's own build. Writing the image at the wrong offset is silent: it flashes, it
# boots, and nothing is installed.
FS_OFFSET=$(( ${VKVM_FS_OFFSET_KB:-1344} * 1024 ))
FS_SIZE=$(( ${VKVM_FS_KB:-0} > 0 ? ${VKVM_FS_KB:-0} * 1024 \
                                 : FLASH_SIZE - FS_OFFSET - 4096 ))
XIP_BASE=$((0x10000000))

#
# PlanetJump, because that is the MIDlet the shipped configuration was verified with.
#
# It used to be StarRaid, and the two disagreed: docs/SETUP.md records Pico 2's hardware
# result for PlanetJump at 176x220, while typing nothing produced a StarRaid image. The
# standard procedure and the evidence now name the same thing (#64).
#
CONTENT="${1:-$HERE/out/planetjump.jar}"
APP_NAME=app.jar
if [[ "${CONTENT,,}" == *.kjx ]]; then
    APP_NAME=app.kjx
fi
LIB_SRC="${LIB_SRC:-${MIDP_BUILD:-/tmp/build-midp-rp2350}/bin/armthumb/jwc_properties.ini}"

if [ ! -f "$LIB_SRC" ]; then
    echo "missing $LIB_SRC -- run scripts/build-phoneme-<target>.sh first" >&2
    exit 1
fi
if [ ! -f "$CONTENT" ]; then
    echo "missing $CONTENT -- supply a JAR or KJX, or run scripts/build-content.sh" >&2
    exit 1
fi
if [ "$APP_NAME" = app.kjx ]; then
    if ! grep -Eq '^microedition\.profiles[[:space:]]*=.*[[:space:]=]KDDIP-' "$LIB_SRC"; then
        echo "KJX needs a MIDP stack built with USE_KDDIP=true" >&2
        exit 1
    fi
    python3 "$HERE/tools/kjx.py" info "$CONTENT" >/dev/null
fi

WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT
mkdir -p "$WORK/root/vkvm/lib"
cp "$LIB_SRC" "$WORK/root/vkvm/lib/"
cp "$CONTENT" "$WORK/root/vkvm/$APP_NAME"

# MIDP's skin images, if the build produced them. The VM starts without them and its own
# user interface (the application manager) does not; StarRaid does not use it.
MIDP_LIB_DIR="${MIDP_LIB_DIR:-${MIDP_BUILD:-/tmp/build-midp-rp2350}/lib}"
if [ -d "$MIDP_LIB_DIR" ]; then
    cp -r "$MIDP_LIB_DIR"/* "$WORK/root/vkvm/lib/" 2>/dev/null || true
fi

#
# What the application manager needs, staged only when it is what was built.
#
# VKVM_BOOT_MODE=ams has to be passed to BOTH this and scripts/build-rp2350.sh. It is not
# read out of the firmware because a .uf2 does not say how it was configured -- so the
# check is here, and the failure it prevents is the manager coming up with no icons, which
# arrives as a NullPointerException from a class that has nothing to do with icons.
#
if [ "${VKVM_BOOT_MODE:-midlet}" = "ams" ]; then
    APPDB_DIR="${APPDB_DIR:-${MIDP_BUILD:-/tmp/build-midp-rp2350}/appdb}"
    if [ ! -d "$APPDB_DIR" ]; then
        echo "VKVM_BOOT_MODE=ams but $APPDB_DIR is missing -- the manager has no icons" >&2
        exit 1
    fi
    mkdir -p "$WORK/root/vkvm/appdb"
    cp "$APPDB_DIR"/*.png "$APPDB_DIR"/_main.ks "$WORK/root/vkvm/appdb/" 2>/dev/null || true

    # Every jar the content build produced, and the manifest naming them. The firmware
    # installs each as its own VM session; see install_all() in main.c.
    if [ "$APP_NAME" = app.kjx ]; then
        printf '%s\n' "$APP_NAME" > "$WORK/root/vkvm/apps.txt"
    else
        if [ ! -f "$HERE/out/apps.txt" ]; then
            echo "VKVM_BOOT_MODE=ams needs out/apps.txt -- run scripts/build-content.sh" >&2
            exit 1
        fi
        cp "$HERE/out/apps.txt" "$WORK/root/vkvm/apps.txt"
        while read -r j; do
            [ -n "$j" ] || continue
            cp "$HERE/out/$j" "$WORK/root/vkvm/$j"
        done < "$HERE/out/apps.txt"
    fi

    #
    # Six lines that exist to set one property.
    #
    # The manager shows a splash screen when getAppProperty("logo-displayed") returns null,
    # which for the internal suite it always does unless the first MIDlet argument names a
    # .jad. That splash is cleared by a java.util.Timer measured not to fire -- 26 seconds
    # of it on the Vita -- so without this the manager never appears at all.
    #
    cat > "$WORK/root/vkvm/lib/manager.jad" <<'JAD'
MIDlet-Name: micromidp Manager
MIDlet-Version: 1.0.0
MIDlet-Vendor: micromidp
MicroEdition-Profile: MIDP-2.0
MicroEdition-Configuration: CLDC-1.1
logo-displayed: 1
JAD
fi

echo "flash ${FLASH_KB} KB, filesystem $((FS_SIZE / 1024)) KB at 0x$(printf %X $FS_OFFSET)"
# uv supplies the pinned littlefs-python wheel; no host C compiler or littlefs checkout is
# needed just to make an image.  The script's PEP 723 metadata keeps this command identical
# on Windows, macOS and Linux.
uv run --python 3.12 --no-build "$HERE/tools/make-image.py" \
    --root "$WORK/root" --filesystem "$WORK/fs.img" --size "$FS_SIZE"

PROG="$HERE/build/rp2350-$BOARD/micromidp.uf2"
if [ ! -f "$PROG" ]; then
    echo "missing $PROG -- run scripts/build-rp2350.sh first" >&2
    exit 1
fi

#
# Named for the board it is for.
#
# It used to be micromidp-rp2350.uf2 for every board, and building a second board silently
# replaced the first board's image with one that will not run on it -- the pin map is
# compiled in. A .uf2 carries no indication of which board it was built for and the boot
# ROM will happily take any of them, so the wrong one looks like a board that boots and
# then shows nothing.
#
OUT="$HERE/out/micromidp-$BOARD.uf2"

mkdir -p "$HERE/out"
uv run --python 3.12 --no-project --no-build "$HERE/scripts/merge-uf2.py" "$PROG" "$WORK/fs.img" \
    "$((XIP_BASE + FS_OFFSET))" "$OUT"

# microMIDP: export from the same staged data and resolved geometry as the image.
if [ -n "${VKVM_IMAGE_KIT:-}" ]; then
    uv run --python 3.12 --no-project --no-build "$HERE/scripts/export-image-kit.py" \
        --target rp2350 --output "$VKVM_IMAGE_KIT" --filesystem-root "$WORK/root" \
        --board "$BOARD" --boot-mode "${VKVM_BOOT_MODE:-midlet}" --firmware "$PROG" \
        --flash-size "$FLASH_SIZE" --fs-offset "$FS_OFFSET" --fs-size "$FS_SIZE"
fi

echo
ls -l "$OUT"
echo
echo "One file, one flash: hold BOOTSEL, plug in, copy $(basename "$OUT")."
echo "Reflashing it also resets the filesystem -- installed suites and save data included."
