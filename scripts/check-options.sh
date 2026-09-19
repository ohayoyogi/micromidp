#!/usr/bin/env bash
#
# Does a build option the CMakeLists declares actually reach it?
#
# WHY THIS EXISTS
#
# A build script forwards options by an explicit list. An option missing from that list
# does not fail: the build succeeds with the board's default and reports on a configuration
# nobody asked for. Nothing warns, because from the build's point of view nothing was asked.
#
# That is not hypothetical and it is not rare. VKVM_AUDIO was added to a CMakeLists and not
# to the script, and the image that came out was tested and discussed for an hour before the
# board's own log gave it away. Looking properly afterwards found NINE more -- including
# VKVM_PANEL_TRACE_FRAMES and VKVM_PANEL_H, which docs/SETUP.md tells people to use when a
# panel misbehaves. Following the documented troubleshooting produced no effect at all.
#
# WHAT THIS CANNOT SEE, so that nobody trusts it too far: it compares two lists of names.
# An option that arrives and is then overridden by a header is a different fault and is
# caught by the compiler (a redefinition warning) and by the board printing what it holds.
# See the build banner in targets/rp2350/src/main.c.
#
set -uo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$HERE"

blue() { printf '\033[1m%s\033[0m\n' "$1"; }
fail=0

#
# Options that are deliberately NOT forwarded, with the reason. An entry here is a claim
# somebody made on purpose, which is the only kind of exception worth having.
#
# VKVM_BOARD and VKVM_BOOT_MODE are passed by name earlier in the scripts rather than
# through the generic loop, because the image script has to be told the same two values and
# they are read from the environment in both places.
#
KNOWN_UNFORWARDED="VKVM_BOARD VKVM_BOOT_MODE VKVM_PANEL VKVM_PANEL_STAGE VKVM_PIN_WALK VKVM_HEAP_IN_PSRAM VKVM_SCREEN"

blue "== CMake が宣言していて、ビルドスクリプトが渡せないオプション"
for target in rp2350; do
    cml="targets/$target/CMakeLists.txt"
    scr="scripts/build-$target.sh"
    [ -f "$cml" ] && [ -f "$scr" ] || continue

    declared=$(grep -oE '^(option|set)\(VKVM_[A-Z_0-9]+' "$cml" | sed 's/^[a-z]*(//' | sort -u)
    forwarded=$(grep -oE 'VKVM_[A-Z_0-9]+' "$scr" | sort -u)

    missing=$(comm -23 <(echo "$declared") <(echo "$forwarded"))
    for m in $missing; do
        case " $KNOWN_UNFORWARDED " in
            *" $m "*) continue ;;
        esac
        echo "   $target: $m は $cml が宣言しているのに $scr が渡しません"
        fail=1
    done
done
[ "$fail" = 0 ] && echo "   (全て渡ります)"

exit "$fail"
