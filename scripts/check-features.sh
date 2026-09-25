#!/usr/bin/env bash
#
# Every board has a row in docs/FEATURES.md.
#
# The table says which features a board can take, and no script can decide that -- it comes
# from measurements and from what the wiring allows. What a script CAN do is notice a board
# that was added to targets/*/boards/ and never added to the table, which is the way this
# kind of document goes wrong: not by saying something false, but by silently not
# mentioning something.
#
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
DOC="$HERE/docs/FEATURES.md"
fail=0

printf '\033[1m%s\033[0m\n' "== FEATURES.md に載っていない基板"
for f in "$HERE"/targets/rp2350/boards/*.cmake "$HERE"/targets/esp32s3/boards/*.h; do
    [ -f "$f" ] || continue
    b="$(basename "$f")"
    b="${b%.cmake}"
    b="${b%.h}"
    case "$b" in
        # Not boards: the sdkconfig fragments sit beside the headers.
        *.sdkconfig) continue ;;
    esac
    if ! grep -q "\`$b\`" "$DOC"; then
        printf '   %s -- docs/FEATURES.md に行を足すこと\n' "$b"
        fail=1
    fi
done
[ "$fail" = 0 ] && echo "   (無し)"
echo

printf '\033[1m%s\033[0m\n' "== FEATURES.md とボード定義の整合性"
PYCMD="python3"
command -v "$PYCMD" >/dev/null 2>&1 || PYCMD="python"
$PYCMD "$HERE/scripts/lib/check-features-consistency.py" "$HERE" || fail=1
echo

exit "$fail"

