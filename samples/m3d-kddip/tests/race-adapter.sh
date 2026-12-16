#!/bin/sh
# SPDX-License-Identifier: MIT
set -eu
# Host-only test. The upstream source is a separate build dependency.
# KDDI_CLASSES points to a directory containing the upstream com/ class tree.
root=$(CDPATH='' cd -- "$(dirname -- "$0")/.." && pwd)
: "${KDDI_CLASSES:?set KDDI_CLASSES to profiles/kddi/src/cldc_application/classes}"
: "${RACE_SRC:=$root/src/com/micromidp/m3d}"
: "${RACE_ADAPTER_SRC:=$RACE_SRC}"
test -f "$KDDI_CLASSES/com/jblend/graphics/m3d/PrimitiveArray.java"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT HUP INT TERM
javac -encoding UTF-8 -d "$tmp" \
    "$KDDI_CLASSES"/com/jblend/graphics/m3d/*.java \
    "$KDDI_CLASSES"/com/sun/midp/lcdui/Graphics3DBridge.java \
    "$root"/tests/javax/microedition/lcdui/Graphics.java \
    "$root"/tests/com/jblend/graphics/m3d/RaceAdapterTest.java \
    "$RACE_ADAPTER_SRC"/Surface.java "$RACE_ADAPTER_SRC"/MIDletRaceRenderer.java \
    "$RACE_SRC"/Circuit.java "$RACE_SRC"/Scene.java "$RACE_SRC"/Fixed.java
java -cp "$tmp" com.jblend.graphics.m3d.RaceAdapterTest "$@"
