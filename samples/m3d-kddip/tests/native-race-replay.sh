#!/bin/sh
# SPDX-License-Identifier: MIT
set -eu
root=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
: "${SOFT3D_DIR:?set SOFT3D_DIR to javacall/implementation/soft3d in the same checkout as KDDI_CLASSES}"
if [ "$#" -ne 1 ]; then
    printf '%s\n' 'usage: native-race-replay.sh OUTPUT_DIRECTORY' >&2
    exit 2
fi
out=$1
mkdir -p "$out"
sh "$root/race-adapter.sh" "$out"
"${CC:-cc}" -std=c99 -O2 -Wall -Wextra -Werror -I "$SOFT3D_DIR" \
    "$root/native-race-replay.c" "$SOFT3D_DIR/soft3d.c" -lm -o "$out/native-race-replay"
for shot in title grid boost; do
    "$out/native-race-replay" "$out/$shot.ppm" < "$out/$shot.trace"
done
