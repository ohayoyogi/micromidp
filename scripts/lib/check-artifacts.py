#!/usr/bin/env python3
"""
Nothing tracked that a build regenerates.

Written after a review found targets/libretro/frame.ppm in the repository -- a 228KB dump
from a test run, committed by accident because .gitignore covered the runner beside it and
not its output. That is the second time build output has been committed here; the first was
116MB of ninja output under tools/, which needed the history rewritten.

Both were invisible for the same reason: a new artifact appears in a directory whose OTHER
contents are legitimately tracked, so nothing looks wrong.

Reports rather than judges. A binary in a repository is sometimes right -- a test fixture,
an icon -- and the answer is to say so beside it, not to have a script decide.
"""
import os
import subprocess
import sys

# Shapes that are output, not source.
SUFFIX = (".o", ".a", ".so", ".elf", ".bin", ".uf2", ".ppm", ".map", ".obj",
          ".log", ".tmp", ".bak", ".orig", ".rej", ".swp", ".pyc", ".class")

# Known-good binaries, with the reason. An entry here is a claim someone made on purpose.
KEEP = {}
# Vendored, compressed bitmap source. These are immutable upstream inputs, not
# build output; the generator records their hashes in its JSON manifest.
KEEP.update({
    "fonts/sources/mplus/mplus_j10r.bdf.gz": "PixelMplus BDF source",
    "fonts/sources/mplus/mplus_j10r-iso-W5.bdf.gz": "PixelMplus ASCII source",
    "fonts/sources/mplus/mplus_j10r-jisx0201.bdf.gz": "PixelMplus kana source",
    "fonts/sources/shinonome/12/kanjic/font_src.bit.gz": "Shinonome 12 JIS source",
    "fonts/sources/shinonome/12/latin1/font_src.bit.gz": "Shinonome 12 Latin source",
    "fonts/sources/shinonome/12/hankaku/font_src_diff.bit.gz": "Shinonome 12 kana source",
    "fonts/sources/shinonome/14/kanjic/font_src.bit.gz": "Shinonome 14 JIS source",
    "fonts/sources/shinonome/14/latin1/font_src.bit.gz": "Shinonome 14 Latin source",
    "fonts/sources/shinonome/14/hankaku/font_src_diff.bit.gz": "Shinonome 14 kana source",
    "fonts/sources/shinonome/16/kanjic/font_src.bit.gz": "Shinonome 16 JIS source",
    "fonts/sources/shinonome/16/latin1/font_src.bit.gz": "Shinonome 16 Latin source",
    "fonts/sources/shinonome/16/hankaku/font_src_diff.bit.gz": "Shinonome 16 kana source",
})
PHONEME_BASE = "5a13f65cff07b2211b7b867c51ada4bb9c7d4f32"


def tracked(root):
    out = subprocess.run(["git", "-C", root, "ls-files", "-z"],
                         capture_output=True, text=True).stdout
    return [f for f in out.split("\0") if f]


def upstream_files(root):
    """Files inherited from the fixed phoneME base are source, fixtures, or legal assets.

    A missing base commit is reported rather than raised. check=True turned it into a
    CalledProcessError naming a SHA and an exit status, which says nothing about what to do
    -- and what to do is on the checkout, not here.
    """
    r = subprocess.run(
        ["git", "-C", root, "ls-tree", "-r", "--name-only", PHONEME_BASE],
        capture_output=True, text=True)
    if r.returncode != 0:
        print(f"check-artifacts: phoneME の基点コミット {PHONEME_BASE} が"
              "このクローンにありません。", file=sys.stderr)
        print("  この検査は基点から来たファイルを除外するので、無いと判定できません。",
              file=sys.stderr)
        print("  CI なら actions/checkout に fetch-depth: 0 を、"
              "手元なら git fetch --unshallow を。", file=sys.stderr)
        sys.exit(1)
    return set(r.stdout.splitlines())


def is_text(path):
    try:
        with open(path, "rb") as f:
            chunk = f.read(8000)
    except OSError:
        return True
    if b"\0" in chunk:
        return False
    return True


def main():
    root = sys.argv[1] if len(sys.argv) > 1 else "."
    found = []
    upstream = upstream_files(root)
    for f in tracked(root):
        if f in KEEP or f in upstream:
            continue
        p = os.path.join(root, f)
        if not os.path.exists(p):
            continue
        why = None
        if f.endswith(SUFFIX):
            why = "generated-looking name"
        elif not is_text(p):
            why = "binary"
        if why:
            found.append("   %-52s %s (%d KB)"
                         % (f, why, os.path.getsize(p) // 1024))
    if found:
        print("\n".join(found))
        print("   -- source or fixture? say so in KEEP. Output? git rm and ignore it.")
        return 1
    print("   (無し)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
