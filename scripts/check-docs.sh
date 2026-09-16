#!/usr/bin/env bash
#
# Claims in the documents that the tree no longer supports.
#
# WHY THIS EXISTS
#
# targets/esp32s3/README.md began with "実機での実行は未確認" for five days after the
# ESP32-S3 ran MIDlets, and told the reader to run scripts/70-build-pme-esp32s3.sh, which
# stopped existing when the scripts were renamed. targets/libretro/README.md named six more
# that were equally gone. Those are the first commands a visitor types.
#
# Nothing could have caught it by reading, because the documents were not wrong when they
# were written. They went wrong when something ELSE changed, and a document has no
# compiler.
#
# So this is the compiler for the parts of a document that CAN be checked: does the file it
# names exist, does the link resolve, and is it claiming to own a fact that belongs
# somewhere else.
#
# WHAT IT CANNOT CHECK is whether the prose is true. That is handled by the rule below
# rather than by a script: ONE FACT, ONE PLACE. A stale sentence is nearly always the
# second copy of something -- the first copy got updated and the second did not. The
# ownership table is what stops there being a second copy.
#
# NOT set -e. This is a reporter: it must run every check and then say what it found, and
# an early exit would hide the sections after the first failure. An earlier version had
# both that bug AND a fixed /tmp path that survived between runs, so a clean tree still
# reported a failure -- the exact shape of staleness this script exists to catch, in the
# script itself.
set -uo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$HERE"

blue() { printf '\033[1m%s\033[0m\n' "$1"; }
fail=0

PHONEME_BASE=5a13f65cff07b2211b7b867c51ada4bb9c7d4f32

#
# WITHOUT THE BASE COMMIT THIS SCRIPT CHECKS NOTHING, AND USED TO SAY NOTHING.
#
# Every document it examines comes from `git diff <base>`. In a shallow clone that commit is
# absent, the diff fails, DOCS comes back empty, and the loop below iterates over no files --
# so the script prints "(無し)" and exits 0 having looked at zero documents. That is what CI
# did on every run after the history was replaced: green, and blind.
#
# A check that reports success without checking is worse than one that fails, so it now
# refuses. The fix is on the checkout, not here: see fetch-depth in .github/workflows/.
#
if ! git cat-file -e "$PHONEME_BASE" 2>/dev/null; then
    echo "check-docs: phoneME の基点コミット $PHONEME_BASE がこのクローンにありません。" >&2
    echo "  この検査は基点との差分から対象文書を選ぶので、無いと 1 件も見ないまま成功します。" >&2
    echo "  CI なら actions/checkout に fetch-depth: 0 を、手元なら git fetch --unshallow を。" >&2
    exit 1
fi

DOCS=$(git diff --name-only --diff-filter=AM "$PHONEME_BASE" -- '*.md')

#
# 1. Every path a document names exists.
#
# The cheapest of these and the one that caught the most: a renamed script leaves working
# prose pointing at nothing.
#
blue "== 参照されているのに存在しないファイル"
missing=$(
for doc in $DOCS; do
    grep -ohE '(^|[^A-Za-z0-9._/-])(vendor|scripts|targets|javacall|content|cldc|midp|pcsl|preverifier|docs|profiles|tools)/[A-Za-z0-9._/-]+' \
        "$doc" 2>/dev/null | sed -E 's/^[^A-Za-z0-9._/-]//; s/[.,)]*$//' | sort -u |
    while read -r ref; do
        # Prose, not a reference: a placeholder, or a stem the sentence completes.
        case "$ref" in *'<'*|*'*'*|*'…'*|*-|*_) continue;; esac
        # Inside a dependency rather than this tree. vendor/ is not committed.
        case "$ref" in vendor/*|javacall/Os*|javacall/*.cpp) continue;; esac
        # Paths documented relative to a generated MIDP output directory.
        case "$ref" in midp/bin/*|midp/appdb|midp/appdb/*|midp/lib/*) continue;; esac
        # Build products are valid things for instructions to name, but by definition do
        # not exist in a clean checkout.  Testing only `[ -e ]` made this check pass in a
        # developer's dirty tree and fail in GitHub Actions for paths such as
        # targets/libretro/test_frontend_pme and targets/esp32s3/build.  The ignore file is
        # already the repository's source of truth for generated paths, and check-ignore
        # also works before the path has been created.
        if git check-ignore "$ref" "$ref/" >/dev/null 2>&1; then continue; fi
        [ -e "$ref" ] && continue
        # Promised but not written yet; see scripts/lib/docs-planned.txt.
        if grep -qE "^$ref[[:space:]]" scripts/lib/docs-planned.txt 2>/dev/null; then continue; fi
        printf '   %-34s -> %s\n' "$doc" "$ref"
    done
done
)
if [ -n "$missing" ]; then printf '%s\n' "$missing"; fail=1; else echo "   (無し)"; fi
echo

#
# 2. Markdown links between documents resolve.
#
blue "== 解決しない相互リンク"
broken=$(
for doc in $DOCS; do
    dir=$(dirname "$doc")
    grep -ohE '\]\([A-Za-z0-9._/-]+\.md\)' "$doc" 2>/dev/null | tr -d ']()' | sort -u |
    while read -r t; do
        [ -e "$dir/$t" ] || printf '   %-34s -> %s\n' "$doc" "$t"
    done
done
)
if [ -n "$broken" ]; then printf '%s\n' "$broken"; fail=1; else echo "   (無し)"; fi
echo

#
# 3. Facts written in a second place.
#
# ONE FACT, ONE PLACE. The owner is listed here; anywhere else, the same sentence is a
# copy waiting to go stale, and it always goes stale in the same direction -- the copy
# says "not verified" long after it was.
#
#   docs/STATUS.md          what has and has not been confirmed on hardware
#   docs/SETUP*.md          wiring, what to buy, how to flash
#   docs/MEMORY.md          heap floors and what fits
#   docs/FONT.md            font metrics
#
blue "== 検証状況を STATUS.md 以外が主張している箇所"
found=0
for doc in $DOCS; do
    case "$doc" in docs/STATUS.md|docs/PHONEME-CHANGES.md|docs/WINDOWS.md) continue;; esac
    # A claim, not a caveat: lines that assert a verification state as a fact about a target.
    if grep -nE '^\*\*.*(実機での実行は未確認|実機未確認|未検証)\*\*' "$doc" >/dev/null 2>&1; then
        grep -nE '^\*\*.*(実機での実行は未確認|実機未確認|未検証)\*\*' "$doc" |
            sed "s|^|   $doc:|"
        found=1
    fi
done
[ "$found" = 1 ] && fail=1 || echo "   (無し)"
echo

#
# 4. Promises that have been kept, and are still listed as promises.
#
# The allowlist works in both directions on purpose. A path that starts existing while it
# is still listed as planned means the document around it is now describing something real
# in the future tense, which is the same staleness pointed the other way.
#
blue "== 予定として登録されたまま、実在するようになったもの"
found=0
while read -r ref rest; do
    case "$ref" in ''|'#'*) continue;; esac
    if [ -e "$ref" ]; then
        printf '   %s は出来ている -- docs-planned.txt から消し、文章を現在形に直すこと\n' "$ref"
        found=1
    fi
done < scripts/lib/docs-planned.txt
[ "$found" = 1 ] && fail=1 || echo "   (無し)"
echo

cat <<'NOTE'
規則: ひとつの事実は、ひとつの場所に。

  古くなった文は、ほぼ必ず「2 つめのコピー」です。1 つめが更新され、2 つめが取り残される。
  検査できるのは参照の生死だけなので、本文の正しさは「2 つめを作らない」ことで守ります。

  | 事実 | 持ち主 |
  |---|---|
  | 実機で何が動いたか | docs/STATUS.md |
  | 配線・買い物・書き込み | docs/SETUP*.md |
  | ヒープの下限 | docs/MEMORY.md |
  | フォントの寸法 | docs/FONT.md |

  他の文書は**リンクする**こと。書き写さないこと。
NOTE

exit $fail
