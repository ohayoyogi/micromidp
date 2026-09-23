#!/usr/bin/env bash
#
# Build the release package for one distribution configuration, from one commit.
#
#   JDK8=/path/to/jdk8 PICO_SDK_PATH=/path/to/pico-sdk scripts/package-release.sh pico2
#   ... scripts/package-release.sh --rev v0.1.0-rc1 pico2
#
# Output, under out/release/:
#   micromidp-<version>-<config>.zip          what a user downloads
#   micromidp-<version>-<config>.zip.sha256   its checksum
#
# The archive holds the image, MANIFEST.txt (what was built, from what, with which effective
# settings), SHA256SUMS, a README, SOURCE.txt and the licences of everything linked in.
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

usage() {
    cat >&2 <<EOF
usage: $0 [--rev <commit>] <config>

configs:
  pico2   Raspberry Pi Pico 2, ILI9341 176x220, no audio, PlanetJump

environment:
  JDK8            JDK 8 install (required)
  PICO_SDK_PATH   pico-sdk checkout (required)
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
# THE DISTRIBUTION CONFIGURATIONS.
#
# BUILD_ENV is what is passed to the build; EXPECT is what the firmware must turn out to
# hold. They are written out even where they equal the defaults, because a default that
# moves should stop the release rather than change what it ships.
#
case "$CONFIG" in
    pico2)
        BOARD=pico2
        JAR=planetjump.jar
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
        ;;
    *)
        echo "unknown config '$CONFIG'" >&2
        usage
        ;;
esac

JDK8="${JDK8:?set JDK8 to a JDK 8 install}"
PICO_SDK_PATH="${PICO_SDK_PATH:?set PICO_SDK_PATH to a pico-sdk checkout}"

SHA=$(git -C "$HERE" rev-parse --verify "$REV^{commit}")
SHORT=$(git -C "$HERE" rev-parse --short=9 "$SHA")
VERSION="${MICROMIDP_VERSION:-$(git -C "$HERE" describe --tags --always --abbrev=9 "$SHA")}"
PKG="micromidp-$VERSION-$CONFIG"

WORK="${RELEASE_WORK:-$HERE/build/release}/$SHORT-$CONFIG"
SRC="$WORK/src"
OUT="$HERE/out/release"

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

git clone --quiet --depth 1 --branch "$LITTLEFS_TAG" "$LITTLEFS_URL" "$SRC/vendor/littlefs" 2>/dev/null ||
    git clone --quiet --branch "$LITTLEFS_TAG" "$LITTLEFS_URL" "$SRC/vendor/littlefs"

export JDK8 PICO_SDK_PATH
export CLDC_BUILD="$WORK/cldc"
export MIDP_BUILD="$WORK/midp"
export JAVACALL_OUT="$SRC/build-javacall-rp2350"
export CLDC_DIST_DIR="$CLDC_BUILD/javacall_rp2350/dist"
# CMake 3.17+ takes this from the environment; the probe below reads the result.
export CMAKE_EXPORT_COMPILE_COMMANDS=ON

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
step "phoneME stack"  "$SRC/scripts/build-phoneme-rp2350.sh"
step "firmware"       "$SRC/scripts/build-rp2350.sh"
step "content"        "$SRC/scripts/build-content.sh"
step "image"          "$SRC/scripts/make-rp2350-image.sh" "$SRC/out/$JAR"

BUILD="$SRC/build/rp2350-$BOARD"
UF2="$SRC/out/micromidp-$BOARD.uf2"
ELF="$BUILD/micromidp.elf"
for f in "$UF2" "$ELF" "$BUILD/compile_commands.json"; do
    [ -f "$f" ] || { echo "missing $f after the build" >&2; exit 1; }
done

#
# Read back what the firmware holds, and hold it to the configuration.
#
EFFECTIVE="$WORK/effective.txt"
python3 "$HERE/scripts/lib/probe-rp2350.py" "$BUILD/compile_commands.json" "$SRC" >"$EFFECTIVE"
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
# The same spelling targets/rp2350/CMakeLists.txt uses, so "-dirty" cannot hide in a prefix.
want_rev=$(git -C "$SRC" rev-parse --short HEAD)
if ! grep -qx "rev=$want_rev" "$EFFECTIVE"; then
    echo "the firmware names source '$(sed -n 's/^rev=//p' "$EFFECTIVE")', not $want_rev" >&2
    exit 1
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
mkdir -p "$STAGE/LICENSES"
cp "$UF2" "$STAGE/"
cp "$SRC/out/$JAR" "$STAGE/"

cp "$SRC/LICENSE"                       "$STAGE/LICENSES/micromidp-GPL-2.0.txt"
mkdir -p "$STAGE/LICENSES/phoneME"
cp "$SRC"/legal/*                       "$STAGE/LICENSES/phoneME/"
cp "$SRC/vendor/littlefs/LICENSE.md"    "$STAGE/LICENSES/littlefs-BSD-3-Clause.md"
cp "$PICO_SDK_PATH/LICENSE.TXT"         "$STAGE/LICENSES/pico-sdk-BSD-3-Clause.txt"
cp "$PICO_SDK_PATH/lib/tinyusb/LICENSE" "$STAGE/LICENSES/tinyusb-MIT.txt"

sdk_rev=$(git -C "$PICO_SDK_PATH" describe --tags --always --dirty 2>/dev/null || echo unknown)
tusb_rev=$(git -C "$PICO_SDK_PATH/lib/tinyusb" describe --tags --always --dirty 2>/dev/null || echo unknown)
lfs_rev=$(git -C "$SRC/vendor/littlefs" rev-parse --short=9 HEAD)
commit_date=$(git -C "$HERE" show -s --format=%cI "$SHA")
elf_size=$(arm-none-eabi-size "$ELF" | awk 'NR==2 {print "text=" $1 " data=" $2 " bss=" $3}')

{
    echo "# micromidp release manifest. key=value; the effective.* values were read from the"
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
    echo "firmware.file=micromidp-$BOARD.uf2"
    echo "firmware.elf=$elf_size"
    echo "midlet.file=$JAR"
    echo "midlet.name=$(unzip -p "$STAGE/$JAR" META-INF/MANIFEST.MF | sed -n 's/^MIDlet-Name: *//p' | tr -d '\r')"
    echo "midlet.version=$(unzip -p "$STAGE/$JAR" META-INF/MANIFEST.MF | sed -n 's/^MIDlet-Version: *//p' | tr -d '\r')"
    echo "toolchain.gcc=$(arm-none-eabi-gcc --version | head -1)"
    echo "toolchain.jdk8=$("$JDK8/bin/java" -version 2>&1 | head -1)"
    echo "toolchain.cmake=$(cmake --version | head -1)"
    echo "dep.pico-sdk=$sdk_rev"
    echo "dep.tinyusb=$tusb_rev"
    echo "dep.littlefs=$LITTLEFS_TAG ($lfs_rev)"
} >"$STAGE/MANIFEST.txt"

cat >"$STAGE/SOURCE.txt" <<EOF
The firmware in this package is built from micromidp, which includes phoneME, under the
GNU General Public License version 2 (LICENSES/micromidp-GPL-2.0.txt).

The complete corresponding source is the commit this package names:

  $REPO_URL/tree/$SHA

and is reproduced with:

  JDK8=... PICO_SDK_PATH=... scripts/package-release.sh --rev $SHA $CONFIG

using pico-sdk $sdk_rev and littlefs $LITTLEFS_TAG, both under the BSD 3-clause licence,
with TinyUSB (MIT) from the pico-sdk. Their licences are in LICENSES/.
EOF

sed -e "s|@PKG@|$PKG|g" -e "s|@SHA@|$SHA|g" -e "s|@UF2@|micromidp-$BOARD.uf2|g" \
    -e "s|@SETUP@|$REPO_URL/blob/$SHA/$SETUP_DOC|g" -e "s|@JAR@|$JAR|g" \
    "$HERE/scripts/release/README-$CONFIG.txt" >"$STAGE/README.txt"

( cd "$STAGE" && find . -type f ! -name SHA256SUMS | LC_ALL=C sort | sed 's|^\./||' |
    xargs sha256sum >SHA256SUMS )

mkdir -p "$OUT"
rm -f "$OUT/$PKG.zip" "$OUT/$PKG.zip.sha256"
# Entries sorted and stamped with the commit time, so that the archive differs between two
# builds of one commit only where the files themselves do.
python3 - "$STAGE" "$OUT/$PKG.zip" "$commit_date" <<'EOF'
import os, sys, zipfile, datetime
stage, dest, when = sys.argv[1], sys.argv[2], datetime.datetime.fromisoformat(sys.argv[3])
root = os.path.basename(stage)
stamp = when.astimezone(datetime.timezone.utc).timetuple()[:6]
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
cat "$STAGE/MANIFEST.txt" | grep -v '^#'
echo
echo "package: $OUT/$PKG.zip"
cat "$OUT/$PKG.zip.sha256"
