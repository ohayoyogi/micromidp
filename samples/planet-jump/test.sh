#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 ohayoyogi

set -euo pipefail
GAME="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT
javac -d "$WORK" \
  "$GAME/src/com/micromidp/planetjump/Trig.java" \
  "$GAME/src/com/micromidp/planetjump/Rules.java" \
  "$GAME/src/com/micromidp/planetjump/Planet.java" \
  "$GAME/src/com/micromidp/planetjump/StageGenerator.java" \
  "$GAME/tests/com/micromidp/planetjump/LogicTest.java"
java -cp "$WORK" com.micromidp.planetjump.LogicTest
