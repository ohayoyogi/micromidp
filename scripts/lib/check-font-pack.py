#!/usr/bin/env python3
"""Validate the linked full-JIS bitmap pack from an nm -S listing."""
import sys

if len(sys.argv) != 3 or sys.argv[2] not in ("standard", "roomy"):
    raise SystemExit("usage: check-font-pack.py <nm-S-output> standard|roomy")

want = {
    "vkvm_japanese_font": None,
    "vkvm_jp_codepoints": 6879 * 2,
    "vkvm_jp_12_full_bits": 6879 * 12 * 2,
    "vkvm_jp_16_full_bits": 6879 * 16 * 2,
}
if sys.argv[2] == "standard":
    want["vkvm_jp_14_full_bits"] = 6879 * 14 * 2

found = {}
with open(sys.argv[1], encoding="ascii", errors="replace") as stream:
    for line in stream:
        fields = line.split()
        if len(fields) >= 4 and fields[-1] in want:
            found[fields[-1]] = int(fields[1], 16)
missing = sorted(set(want) - set(found))
bad = [(name, found.get(name), size) for name, size in want.items()
       if name in found and size is not None and found[name] != size]
if missing or bad:
    raise SystemExit(f"full-JIS pack mismatch: missing={missing} bad={bad}")
