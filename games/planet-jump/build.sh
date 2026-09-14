#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
GAME="$ROOT/games/planet-jump"
NAME=PlanetJump
OUT="$GAME/dist"
mkdir -p "$OUT"

# midletc is supplied by the repository's devcontainer.
OUT="$OUT" MIDLET_CLASS=com.micromidp.planetjump.PlanetJumpMIDlet \
  MIDLET_VENDOR=micromidp midletc "$NAME" "$GAME/src" "$@"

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
