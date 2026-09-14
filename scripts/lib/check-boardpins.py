#!/usr/bin/env python3
"""
No pin does two jobs.

Written straight after assigning GP14 to both SOFT2 and I2C SDA in a new board file. The
compiler cannot see it -- both are just integers -- and the board would have built, flashed,
and then behaved as though one of the two features were broken, which is a long way to
travel for a typo.

Reads every board header's VKVM_PIN_* and reports any number used twice. Shared pins that
are deliberate are declared in the header with a "shared" comment on the line.
"""
import os
import re
import sys

PIN = re.compile(r'^\s*#define\s+(VKVM_PIN_[A-Z0-9_]+)\s+(\d+)(.*)$')


def check(path, rel):
    seen = {}
    problems = []
    with open(path, encoding="utf-8", errors="replace") as f:
        for i, line in enumerate(f, 1):
            m = PIN.match(line)
            if not m:
                continue
            name, pin, rest = m.group(1), int(m.group(2)), m.group(3)
            # A pin two peripherals share on purpose says so on its own line.
            if "shared" in rest.lower():
                continue
            if pin in seen:
                problems.append("   %s:%d  GP%d は %s と %s の二重使用"
                                % (rel, i, pin, seen[pin], name))
            else:
                seen[pin] = name
    return problems


def main():
    root = sys.argv[1] if len(sys.argv) > 1 else "."
    problems = []
    for dirpath, _, names in os.walk(os.path.join(root, "targets")):
        if os.path.basename(dirpath) != "boards":
            continue
        for n in sorted(names):
            if n.endswith(".h"):
                p = os.path.join(dirpath, n)
                problems += check(p, os.path.relpath(p, root))
    if problems:
        print("\n".join(problems))
        return 1
    print("   (重複無し)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
