#!/usr/bin/env bash
# Run the packaged core without installing it into distribution-specific RetroArch paths.
set -euo pipefail

PACKAGE_DIR=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
RETROARCH_BIN="${RETROARCH_BIN:-retroarch}"
SAVE_DIR="${MICROMIDP_SAVE_DIR:-$PACKAGE_DIR/save}"
CORE="$PACKAGE_DIR/cores/micromidp_libretro.so"
SYSTEM="$PACKAGE_DIR/system"
INFO="$PACKAGE_DIR/info"
CONTENT="${1:-}"

command -v "$RETROARCH_BIN" >/dev/null || { echo "RetroArch not found: $RETROARCH_BIN" >&2; exit 1; }
RETROARCH_PATH=$(command -v "$RETROARCH_BIN")
case "$(file "$RETROARCH_PATH")" in
    *"ELF 32-bit"*"ARM"*) ;;
    *) echo "RetroArch must be a 32-bit ARM executable: $RETROARCH_PATH" >&2; exit 1 ;;
esac
[ -f "$CORE" ] || { echo "missing core: $CORE" >&2; exit 1; }
if [ -n "$CONTENT" ]; then
    CONTENT=$(cd "$(dirname "$CONTENT")" && pwd)/$(basename "$CONTENT")
    [ -f "$CONTENT" ] || { echo "content not found: $CONTENT" >&2; exit 1; }
fi

mkdir -p "$SAVE_DIR/states"
CONFIG="$SAVE_DIR/retroarch-micromidp.cfg"
{
    printf 'libretro_directory = "%s"\n' "$PACKAGE_DIR/cores"
    printf 'libretro_info_path = "%s"\n' "$INFO"
    printf 'system_directory = "%s"\n' "$SYSTEM"
    printf 'savefile_directory = "%s"\n' "$SAVE_DIR"
    printf 'savestate_directory = "%s"\n' "$SAVE_DIR/states"
} > "$CONFIG"

if [ -n "$CONTENT" ]; then
    exec "$RETROARCH_BIN" --appendconfig "$CONFIG" -L "$CORE" "$CONTENT"
else
    exec "$RETROARCH_BIN" --appendconfig "$CONFIG" -L "$CORE"
fi
