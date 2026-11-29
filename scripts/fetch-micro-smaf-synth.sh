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
REV="${MSS_REV:-c367a79b987ca07f267179d28cfcbe2646790fe8}"
DIR="$HERE/third_party/micro-smaf-synth"

mkdir -p "$HERE/third_party"
if [ ! -d "$DIR/.git" ]; then
    git clone --quiet "$REPO" "$DIR"
fi
git -C "$DIR" fetch --quiet origin
git -C "$DIR" -c advice.detachedHead=false checkout --quiet "$REV"
echo "micro-smaf-synth at $(git -C "$DIR" rev-parse --short HEAD) in $DIR"
