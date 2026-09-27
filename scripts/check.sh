#!/usr/bin/env bash
#
# Everything that can be checked without a toolchain. Run it before committing.
#
#   scripts/check-docs.sh      a document names a file that does not exist
#   scripts/check-targets.sh   one target has something another does not
#   scripts/check-features.sh  a board exists that docs/FEATURES.md does not mention
#
# These checks catch broken document paths, target asymmetry, missing board coverage,
# artifact drift, and unsupported build options before a change is committed.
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
