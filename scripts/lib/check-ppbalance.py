#!/usr/bin/env python3
"""
Every #if in the tree is closed.

Cheap, needs no toolchain, and it earned its place the moment it was written: a #else
added while introducing a third panel controller went unclosed, and the report said the
build had passed because the line that got matched was the BOOTLOADER's size rather than
the application's. The compiler always knew. Nothing had asked it in a form that was hard
to misread.

Reports the file and the line the unclosed #if opened on, because "unterminated #else" a
hundred lines later is the compiler's answer to a different question.
"""
import os
import re
import sys

IF = re.compile(r"#\s*if")
ENDIF = re.compile(r"#\s*endif")


def check(path, rel):
    depth, first = 0, None
    bad = []
    with open(path, encoding="utf-8", errors="replace") as f:
        for i, line in enumerate(f, 1):
            t = line.lstrip()
            if IF.match(t):
                if depth == 0:
                    first = i
                depth += 1
            elif ENDIF.match(t):
                depth -= 1
                if depth < 0:
                    bad.append("   %s:%d  #endif が余分" % (rel, i))
                    depth = 0
    if depth:
        bad.append("   %s  #if が %d 個閉じていない（最も外側は %d 行目）"
                   % (rel, depth, first))
    return bad


def main():
    root = sys.argv[1] if len(sys.argv) > 1 else "."
    problems = []
    for base in ("targets", "javacall"):
        for dirpath, dirs, names in os.walk(os.path.join(root, base)):
            dirs[:] = [d for d in dirs if d not in ("build", "obj")]
            for n in sorted(names):
                if n.endswith((".c", ".h")):
                    p = os.path.join(dirpath, n)
                    problems += check(p, os.path.relpath(p, root))
    if problems:
        print("\n".join(problems))
        return 1
    print("   (全ファイル均衡)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
