#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 ohayoyogi

set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
GAME="$ROOT/samples/planet-jump"
NAME=PlanetJump
OUT="$GAME/dist"
mkdir -p "$OUT"

# midletc is supplied by the repository's devcontainer.
OUT="$OUT" MIDLET_CLASS=com.micromidp.planetjump.PlanetJumpMIDlet \
  MIDLET_VENDOR=micromidp midletc "$NAME" "$GAME/src" "$@"

# Keep the game's complete MIT notice beside the classes in every standalone JAR.
command -v jar >/dev/null || { echo 'jar is required to embed samples/planet-jump/LICENSE' >&2; exit 1; }
LICENSE_TMP=$(mktemp -d)
trap 'rm -rf "$LICENSE_TMP"' EXIT
mkdir -p "$LICENSE_TMP/META-INF"
cp "$GAME/LICENSE" "$LICENSE_TMP/META-INF/LICENSE"
jar uf "$OUT/$NAME.jar" -C "$LICENSE_TMP" META-INF/LICENSE

SIZE=$(wc -c < "$OUT/$NAME.jar" | tr -d ' ')
cat > "$OUT/$NAME.jad" <<EOF
MIDlet-Name: PlanetJump
MIDlet-Version: 1.0.0
MIDlet-Vendor: micromidp
MIDlet-Jar-URL: PlanetJump.jar
MIDlet-Jar-Size: $SIZE
MicroEdition-Profile: MIDP-2.0
MicroEdition-Configuration: CLDC-1.1
MIDlet-1: PlanetJump,,com.micromidp.planetjump.PlanetJumpMIDlet
EOF
echo "$OUT/$NAME.jad  $SIZE B jar"
