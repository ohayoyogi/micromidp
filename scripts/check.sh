#!/usr/bin/env bash
#
# Everything that can be checked without a toolchain. Run it before committing.
#
#   scripts/check-docs.sh      a document names a file that does not exist
#   scripts/check-targets.sh   one target has something another does not
#   scripts/check-features.sh  a board exists that docs/FEATURES.md does not mention
#
# Both exist because the same two mistakes kept recurring and neither was findable by
# reading: a renamed script leaves working prose pointing at nothing, and a fix applied to
# one target is invisible from the other. See the header of each for what it cost.
#
set -uo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"

printf '\033[1m%s\033[0m\n' "== 追跡されている生成物"
python3 "$HERE/scripts/lib/check-artifacts.py" "$HERE"; arts=$?
echo

printf '\033[1m%s\033[0m\n' "== ボードヘッダのピン重複"
python3 "$HERE/scripts/lib/check-boardpins.py" "$HERE"; pins=$?
echo

bash "$HERE/scripts/check-docs.sh"; docs=$?
echo
bash "$HERE/scripts/check-features.sh"; feats=$?
bash "$HERE/scripts/check-options.sh"; opts=$?

bash "$HERE/scripts/check-targets.sh"

# Only the document check fails the run. Target asymmetry is reported, not enforced: some
# of it is correct and permanent, and a check that cries wolf gets silenced.
exit $(( docs || pins || arts || feats || opts ))
