#!/usr/bin/env bash
#
# Link the phoneME core into RetroArch and package a Vita vpk.
#
# The same arrangement as scripts/53, which does this for the miniJVM core, and the same
# reasoning applies -- read that script's header for why there is no salamander and why
# the core .self is a copy of eboot.bin. What differs here:
#
#   the core        micromidp_libretro_vita.a (scripts/66 builds it and its whole stack)
#   TITLE ID        VKVM00003, so all three vpks can sit on one device at once
#   the assets      MIDP's lib/ goes INSIDE the vpk
#
# That last one matters. The core needs jwc_properties.ini and the chameleon skin, and
# looks for them in the frontend's system directory first -- ux0:data/retroarch/system,
# which a fresh install does not have. So the vpk carries them at app0:/micromidp/lib
# and the core falls back to that. Without it the first launch would need the user to copy
# files by hand, and the failure if they did not would be
# "Missing MAIN_MEMORY_CHUNK_SIZE property", which says nothing about a missing directory.
set -eu
# Derived from this script, not baked in: a clone lands wherever the user put it.
ROOT="${MICROMIDP_ROOT:-$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)}"
RA="$ROOT/retroarch"
TITLEID="${TITLEID:-VKVM00003}"
CORE="$ROOT/targets/libretro/micromidp_libretro_vita.a"
ASSETS="$ROOT/midp/build/javacall/output"

if [ ! -f "$CORE" ]; then
    echo "missing $CORE -- run scripts/build-phoneme-vita.sh first" >&2
    exit 1
fi
if [ ! -d "$RA" ]; then
    echo "cloning RetroArch (~370MB)..."
    git clone --depth 1 https://github.com/libretro/RetroArch.git "$RA"
fi

cp "$CORE" "$RA/libretro_vita.a"

# make has no dependency from retroarch_vita.elf to libretro_vita.a, so swapping the core
# in leaves it saying "Nothing to be done" and the vpk silently keeps the PREVIOUS core.
# Caught once by noticing the eboot's md5 had not changed; force the relink.
rm -f "$RA/retroarch_vita.elf" "$RA/retroarch_vita.velf" "$RA/eboot.bin"

# The MIDP data that goes into the vpk.
rm -rf "$RA/pme-lib" && mkdir -p "$RA/pme-lib"
cp "$ASSETS"/lib/* "$RA/pme-lib/"
cp "$ASSETS/bin/arm/jwc_properties.ini" "$RA/pme-lib/"

# The application manager's resources and the one property that skips its splash screen.
#
# appdb is MIDP's own name for the suite store, and the manager reads its icons from there
# rather than from lib/ -- without them it throws out of a static initialiser before it has
# a screen. The core copies them in on first use; they ship beside lib/ so that a vpk is
# still self-contained.
rm -rf "$RA/pme-appdb" && mkdir -p "$RA/pme-appdb"
cp "$ASSETS"/appdb/*.png "$ASSETS"/appdb/_main.ks "$RA/pme-appdb/"
cat > "$RA/pme-lib/manager.jad" <<'JAD'
MIDlet-Name: micromidp Manager
MIDlet-Version: 1.0.0
MIDlet-Vendor: micromidp
MicroEdition-Profile: MIDP-2.0
MicroEdition-Configuration: CLDC-1.1
logo-displayed: 1
JAD

# Unifont, if it was generated. 8x16 half-width and 16x16 full-width with fixed advances --
# the dimensions the handsets of the period used -- so a MIDlet that places text by hand
# rather than by stringWidth lands where it meant to. The system font is proportional and
# a third taller, which is better looking and worse for those MIDlets. Selectable at
# runtime, so both are available; it costs 3.7MB in the vpk and about 2MB of heap when
# chosen, because the loader keeps every glyph.
UNIFONT="$ROOT/out/libretro-system/micromidp/lib/unifont.hex"
if [ -f "$UNIFONT" ]; then
    cp "$UNIFONT" "$RA/pme-lib/"
    echo "staged unifont.hex ($(stat -c%s "$UNIFONT") bytes)"
else
    echo "note: no unifont.hex staged; only the system font will be available"
fi
echo "vpk will carry $(ls "$RA/pme-lib" | wc -l) files at app0:/micromidp/lib"

chmod -R 777 "$RA" 2>/dev/null || true
docker run --rm -v "$ROOT":/work vitasdk-devcontainer bash -lc "
set -e
cd /work/retroarch
make -f Makefile.griffin platform=vita -j\$(nproc)
rm -rf vpkroot && mkdir -p vpkroot/sce_sys vpkroot/info vpkroot/micromidp/lib vpkroot/micromidp/appdb
vita-make-fself -c -s retroarch_vita.velf vpkroot/eboot.bin
cp vpkroot/eboot.bin vpkroot/micromidp_libretro.self
vita-mksfoex -s TITLE_ID=$TITLEID 'micromidp (J2ME)' -d ATTRIBUTE2=12 vpkroot/sce_sys/param.sfo
cp dist/info/micromidp_libretro.info vpkroot/info/
cp pme-lib/* vpkroot/micromidp/lib/
mkdir -p vpkroot/micromidp/appdb && cp pme-appdb/* vpkroot/micromidp/appdb/
cd vpkroot
find . -type f | sed 's|^\./||' | while read f; do echo \"-a \$f=\$f\"; done > /tmp/vpkargs
vita-pack-vpk -s sce_sys/param.sfo -b eboot.bin \$(cat /tmp/vpkargs | tr '\n' ' ') \
  ../micromidp_vita.vpk
"

mkdir -p "$ROOT/out/vita"
cp "$RA/micromidp_vita.vpk" "$ROOT/out/vita/"
ls -la "$ROOT/out/vita/micromidp_vita.vpk"

# Is the core actually in there? A vpk that silently linked the dummy core would look
# identical from the outside.
echo "--- core embedded? ---"
strings "$RA/retroarch_vita.elf" | grep -E "micromidp \(J2ME\)|INSTALLING|micromidp" | sort -u | head
# The elf must be newer than the core archive it was supposed to link.
if [ "$RA/retroarch_vita.elf" -ot "$RA/libretro_vita.a" ]; then
    echo "ERROR: the elf is older than the core it should contain" >&2
    exit 1
fi
