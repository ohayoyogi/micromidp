#!/usr/bin/env bash
# Build phoneME's host-native preverifier outside the tracked source directories.
set -euo pipefail

ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
OUT="${HOST_PREVERIFIER_OUT:-$ROOT/build/host/preverifier}"
HOST_CC="${HOST_CC:-gcc}"

mkdir -p "$OUT"
# -B is intentional: upstream's small Makefile does not declare header dependencies.
make -B -C "$OUT" -f "$ROOT/preverifier/build/linux/Makefile" \
    TOP="$ROOT/preverifier" SRC_DIR="$ROOT/preverifier/src" \
    CC="$HOST_CC -std=gnu89 -fcommon" LD="$HOST_CC" >&2

test -x "$OUT/preverify"
printf '%s\n' "$OUT/preverify"
