#!/usr/bin/env bash
#
# Fetches micro-smaf-synth (the FM synthesiser behind VKVM_SYNTH=mss, MIT, its own repository)
# into third_party/micro-smaf-synth at the revision this tree was tested with.
#
#   scripts/fetch-micro-smaf-synth.sh            clone or update third_party/micro-smaf-synth
#   MSS_REV=<commit> scripts/fetch-micro-smaf-synth.sh   another revision
#
# third_party/ is not tracked. Pass MSS_DIR=<path> to a build to use a checkout elsewhere.
#
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
REPO="${MSS_REPO:-https://github.com/ohayoyogi/micro-smaf-synth.git}"
# The revision micromidp was built and tested with (docs/AUDIO.md).
REV="${MSS_REV:-f91b193c12b74954eb71f573a40a9c68ea600224}"
DIR="$HERE/third_party/micro-smaf-synth"

mkdir -p "$HERE/third_party"
if [ ! -d "$DIR/.git" ]; then
    git clone --quiet "$REPO" "$DIR"
fi
git -C "$DIR" fetch --quiet origin
git -C "$DIR" -c advice.detachedHead=false checkout --quiet "$REV"
echo "micro-smaf-synth at $(git -C "$DIR" rev-parse --short HEAD) in $DIR"
