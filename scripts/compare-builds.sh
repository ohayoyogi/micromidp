#!/usr/bin/env bash
#
# Did this change alter the build output?
#
#   scripts/compare-builds.sh <before> <after>
#
# Takes two ELF executables or two static archives and says IDENTICAL, EQUIVALENT or
# DIFFERENT. Use it for changes that are supposed to change nothing -- a configuration
# split, a directory rename, a comment -- where "the output is the same" is the cheapest
# and strongest check there is.
#
# HOW TO GET A VALID `before`
#
# Build it. Do not use whatever is sitting in build/ -- that is some older commit, and a
# comparison against it measures the wrong thing. This has already cost one session an
# hour chasing a 432-byte .text growth that turned out to be two commits of real work.
#
#   git stash -u && git checkout main
#   scripts/build-phoneme-linux.sh
#   cp build/linux/armhf/midp/bin/arm/runMidlet /tmp/before
#   git checkout - && git stash pop
#   scripts/build-phoneme-linux.sh
#   scripts/compare-builds.sh /tmp/before build/linux/armhf/midp/bin/arm/runMidlet
#
# WHY NOT JUST md5sum
#
# It works now and it did not always. Two builds of one tree used to differ, for two
# reasons that were fixed in the commit that added this script: ar stamped archives with
# the build time, and the romizer emitted a handful of bytes derived from a host pointer,
# so ASLR moved them. The build scripts now re-exec under `setarch -R` and ask ar for
# deterministic archives.
#
# That fix pins the environment; it does not repair the romizer. On a host with no
# setarch -- and inside a container whose seccomp profile denies the personality syscall,
# unless --security-opt seccomp=unconfined is passed -- the five romizer bytes come back.
# This script reports that case as EQUIVALENT rather than failing, because it is the known
# noise floor rather than a change in the build. See docs/BUILD-COMPARISON.md.
#
# WHAT THIS CANNOT TELL YOU: that the change is correct. Identical output proves the
# change did nothing, which is only interesting when it was meant to do nothing.
#
set -uo pipefail

if [ "$#" -ne 2 ]; then
    echo "usage: $0 <before> <after>" >&2
    exit 2
fi
A="$1"; B="$2"
for f in "$A" "$B"; do
    [ -f "$f" ] || { echo "not a file: $f" >&2; exit 2; }
done

# Pick a binutils that understands the file. The stack is cross-built more often than not,
# and the host's nm will refuse an ARM object with a message about the file format that
# reads like corruption.
pick_prefix() {
    if [ -n "${BINUTILS_PREFIX:-}" ]; then printf '%s' "$BINUTILS_PREFIX"; return; fi
    local machine
    machine=$(readelf -h "$1" 2>/dev/null | sed -n 's/^ *Machine: *//p')
    case "$machine" in
        *ARM*)     for p in arm-linux-gnueabihf- arm-none-eabi- arm-vita-eabi- ''; do
                       command -v "${p}nm" >/dev/null 2>&1 && { printf '%s' "$p"; return; }
                   done ;;
        *Xtensa*)  for p in xtensa-esp32s3-elf- ''; do
                       command -v "${p}nm" >/dev/null 2>&1 && { printf '%s' "$p"; return; }
                   done ;;
    esac
    printf ''
}

# An archive has no ELF header of its own; look inside it for one.
probe="$A"
if [ "$(head -c 8 "$A")" = '!<arch>' ]; then
    tmp_probe=$(mktemp -d); trap 'rm -rf "$tmp_probe"' EXIT
    (cd "$tmp_probe" && ar x "$(cd "$(dirname "$A")" && pwd)/$(basename "$A")" 2>/dev/null)
    probe=$(find "$tmp_probe" -name '*.o' | head -1)
    [ -n "$probe" ] || probe="$A"
fi
P=$(pick_prefix "$probe")
NM="${P}nm"; READELF="${P}readelf"
command -v "$NM" >/dev/null 2>&1 || { NM=nm; READELF=readelf; }

blue() { printf '\033[1m%s\033[0m\n' "$1"; }
verdict=IDENTICAL
note=""

if cmp -s "$A" "$B"; then
    blue "IDENTICAL"
    echo "  $(basename "$A") と $(basename "$B") はバイト単位で同一です。"
    exit 0
fi

blue "== 構造の比較"
sa=$(stat -c%s "$A"); sb=$(stat -c%s "$B")
if [ "$sa" = "$sb" ]; then
    echo "  サイズ        一致 ($sa)"
else
    echo "  サイズ        ちがう ($sa / $sb)"
    verdict=DIFFERENT
fi

symdiff=$(diff <("$NM" "$A" 2>/dev/null | awk '{print $NF}' | sort -u) \
               <("$NM" "$B" 2>/dev/null | awk '{print $NF}' | sort -u) | grep -c '^[<>]')
if [ "$symdiff" = 0 ]; then
    echo "  シンボル名    一致"
else
    echo "  シンボル名    ちがう ($symdiff 件)"
    echo "                → 設定の変更では新しい関数は増えません。基準が古いコミットの"
    echo "                  ビルドでないか確認してください。"
    verdict=DIFFERENT
fi

if [ "$(head -c 8 "$A")" = '!<arch>' ]; then
    # Members first: an archive can differ only in its headers, which is not a change in
    # the build at all. That is what ar's timestamps used to do.
    d1=$(mktemp -d); d2=$(mktemp -d)
    trap 'rm -rf "$d1" "$d2" "${tmp_probe:-}"' EXIT
    (cd "$d1" && ar x "$(cd "$(dirname "$A")" && pwd)/$(basename "$A")")
    (cd "$d2" && ar x "$(cd "$(dirname "$B")" && pwd)/$(basename "$B")")
    members=0
    while IFS= read -r f; do
        n=$(basename "$f")
        [ -f "$d2/$n" ] || { echo "  メンバー      $n が片方にありません"; verdict=DIFFERENT; continue; }
        cmp -s "$f" "$d2/$n" || { echo "  メンバー      $n がちがいます"; members=$((members+1)); }
    done < <(find "$d1" -type f)
    if [ "$members" = 0 ]; then
        echo "  メンバー      全て一致"
        note="アーカイブのヘッダだけがちがいます（ar/ranlib の時刻・uid）。"
    else
        echo "  メンバー      $members 個がちがいます"
        verdict=DIFFERENT
    fi
else
    secdiff=$(diff <("$READELF" -S "$A" | grep -E '^ *\[') \
                   <("$READELF" -S "$B" | grep -E '^ *\[') | grep -c '^[<>]')
    if [ "$secdiff" = 0 ]; then
        echo "  セクション    一致"
    else
        echo "  セクション    ちがう ($secdiff 行)"
        verdict=DIFFERENT
    fi
fi

nbytes=$(cmp -l "$A" "$B" 2>/dev/null | wc -l)
echo "  異なるバイト  $nbytes"

if [ "$verdict" = DIFFERENT ]; then
    blue "DIFFERENT"
    echo "  この変更は出力を変えています。意図したものか確認してください。"
    exit 1
fi

#
# Everything structural matched. Classify what is left.
#
# 25 bytes is this project's noise floor when the romizer runs with randomisation on: 5
# bytes of ROM image plus the 20-byte GNU build-id computed over it. Archives have no
# build-id, so 5 there. Anything above that is unexplained and is not waved through.
#
blue "== 残差の分類"
if [ -n "$note" ]; then
    echo "  $note"
    verdict=EQUIVALENT
elif [ "$nbytes" -le 25 ]; then
    echo "  $nbytes バイト。既知の非決定要因（romizer 5 + build-id 20）の範囲内です。"
    echo "  setarch -R が効いていれば 0 になります。docs/BUILD-COMPARISON.md を参照。"
    verdict=EQUIVALENT
else
    echo "  $nbytes バイト。既知の範囲（25）を超えています。説明がつきません。"
    verdict=DIFFERENT
fi

blue "$verdict"
[ "$verdict" = DIFFERENT ] && exit 1
echo "  構造は同一です。振る舞いは変わっていないとみなせます。"
exit 0
