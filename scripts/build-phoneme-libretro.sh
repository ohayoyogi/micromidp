#!/usr/bin/env bash
# Compatibility entrypoint. The Linux phoneME stack does not depend on libretro.
set -euo pipefail
ROOT="${MICROMIDP_ROOT:-$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)}"
if [ "${1:-}" = --print-config ]; then
    "$ROOT/scripts/build-phoneme-linux.sh" "$@" |
        sed -e 's/^LINUX_ARCH\t/LIBRETRO_ARCH\t/' -e 's/^LINUX_OUT\t/LIBRETRO_OUT\t/'
else
    exec "$ROOT/scripts/build-phoneme-linux.sh" "$@"
fi
