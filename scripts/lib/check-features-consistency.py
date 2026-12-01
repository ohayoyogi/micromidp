#!/usr/bin/env python3
"""
Board headers vs docs/FEATURES.md consistency check.

Ensures that the capabilities declared in docs/FEATURES.md match the hardware
definitions in targets/*/boards/*.h.

Specifically checks:
1. Every board defined in targets/*/boards/*.h appears as a column in the matrix.
2. Every cell contains a valid status symbol (✅, ○, ✕, ─).
3. 12-key keypad (MCP23017):
   - If VKVM_HAS_KEYPAD == 1, FEATURES.md must NOT be ✕.
   - If a board has no free pins for keypad (e.g. esp32s3-zero), it must NOT be ✅ or ○.
4. Screen 240x320:
   - If RP2350 has no PSRAM (VKVM_HAS_PSRAM == 0), 240x320 must NOT be ✅ or ○.
   - If a board has PSRAM (VKVM_HAS_PSRAM == 1), 240x320 must NOT be ✕.
5. Audio:
   - If VKVM_HAS_AUDIO == 1, FEATURES.md must NOT be ✕.
   - If a board is known to have physical pin constraints preventing I2S (mini-a)
     or flash constraints (usb-a), audio must NOT be ✅ or ○.
6. AMS:
   - Boards without soft keys / flash (usb-a) must NOT be ✅ or ○.
"""
import os
import re
import sys

# Mapping between matrix column alias and canonical board name
ALIAS_TO_CANONICAL = {
    "pico2": "pico2",
    "usb-a": "rp2350-usb-a",
    "plus2": "pico-plus2",
    "mini-a": "rp2350b-mini-a",
    "s3-nano": "esp32s3-nano",
    "yd-23": "yd-esp32-23",
    "s3-zero": "esp32s3-zero",
}

CANONICAL_TO_ALIAS = {v: k for k, v in ALIAS_TO_CANONICAL.items()}
# Distribution presets reuse the physical Nano header and its capability column.
CANONICAL_TO_ALIAS["esp32s3-nano-jp"] = "s3-nano"


def parse_macro_defines(path):
    macros = {}
    if not os.path.exists(path):
        return macros
    define_re = re.compile(r"^\s*#define\s+([A-Za-z0-9_]+)(?:\s+([A-Za-z0-9_]+))?")
    with open(path, encoding="utf-8", errors="replace") as f:
        for line in f:
            m = define_re.match(line)
            if m:
                name = m.group(1)
                val = m.group(2)
                try:
                    macros[name] = int(val) if val is not None else 1
                except (ValueError, TypeError):
                    macros[name] = val
    return macros


def parse_features_matrix(doc_path):
    matrix = {}
    columns = []
    in_matrix = False

    with open(doc_path, encoding="utf-8", errors="replace") as f:
        for line in f:
            line_str = line.strip()
            if "機能対応マトリクス" in line_str:
                in_matrix = True
                continue
            if in_matrix:
                if line_str.startswith("## ") or line_str.startswith("---"):
                    if matrix:
                        break
                    continue
                if not line_str.startswith("|"):
                    continue
                cells = [c.strip() for c in line_str.split("|")[1:-1]]
                if not cells or all(c.startswith("-") or c.startswith(":-") for c in cells):
                    continue
                # Header row: | カテゴリ | 機能 | pico2 | usb-a | ... |
                if "機能" in cells:
                    feat_idx = cells.index("機能")
                    columns = cells[feat_idx + 1:]
                    continue
                if columns:
                    # Data row: | **カテゴリ** | 機能名 | val1 | val2 | ... |
                    if len(cells) >= len(columns) + 1:
                        feat_name = cells[1] if len(cells) > len(columns) + 1 else cells[0]
                        feat_clean = re.sub(r"[\*`]", "", feat_name).strip()
                        vals = cells[-len(columns):]
                        row_vals = {}
                        for col, v in zip(columns, vals):
                            v_clean = re.sub(r"\*\*|\*", "", v).strip()
                            row_vals[col] = v_clean
                        matrix[feat_clean] = row_vals

    return columns, matrix


def check(root):
    doc_path = os.path.join(root, "docs", "FEATURES.md")
    if not os.path.exists(doc_path):
        return [f"docs/FEATURES.md が見つかりません: {doc_path}"]

    columns, matrix = parse_features_matrix(doc_path)
    if not columns or not matrix:
        return ["docs/FEATURES.md の機能対応マトリクスを解析できませんでした"]

    # Locate board headers
    board_headers = {}
    for dirpath, _, names in os.walk(os.path.join(root, "targets")):
        if os.path.basename(dirpath) != "boards":
            continue
        for n in names:
            if n.endswith(".h"):
                bname = n[:-2]
                board_headers[bname] = os.path.join(dirpath, n)

    problems = []

    # 1. Check matrix column completeness
    for bname in sorted(board_headers.keys()):
        alias = CANONICAL_TO_ALIAS.get(bname, bname)
        if alias not in columns and bname not in columns:
            problems.append(
                f"   基板 {bname} の列が FEATURES.md のマトリクスにありません"
            )

    # 2. Parse board macros
    board_macros = {}
    for bname, hpath in board_headers.items():
        board_macros[bname] = parse_macro_defines(hpath)

    # 3. Check cell symbols and consistency against board definitions
    valid_symbols = {"✅", "○", "✕", "─"}

    for feat, row in matrix.items():
        for col, sym in row.items():
            base_sym = sym.split()[0] if sym else ""
            if base_sym not in valid_symbols:
                problems.append(
                    f"   FEATURES.md: '{feat}' の '{col}' 列に無効な記号 '{sym}' があります"
                )

    def get_sym(feat_keyword, col):
        for f, row in matrix.items():
            if feat_keyword in f:
                val = row.get(col, "")
                return val.split()[0] if val else ""
        return None

    # Check rule: 12-key keypad (MCP23017)
    for alias, bname in ALIAS_TO_CANONICAL.items():
        if alias not in columns:
            continue
        sym = get_sym("12 キー", alias)
        if not sym:
            continue
        macros = board_macros.get(bname, {})

        # If header declares VKVM_HAS_KEYPAD 1, doc must not say ✕
        if macros.get("VKVM_HAS_KEYPAD") == 1:
            if sym == "✕":
                problems.append(
                    f"   {bname} ({alias}): ヘッダで VKVM_HAS_KEYPAD=1 ですが、FEATURES.md では ✕ になっています"
                )

        # If board has no pin capacity for keypad (esp32s3-zero)
        if bname == "esp32s3-zero":
            if sym != "✕":
                problems.append(
                    f"   {bname} ({alias}): ピン不足（12本使い切り）のため 12キー非対応のはずですが、FEATURES.md では {sym} になっています"
                )

    # Check rule: Screen 240x320
    for alias, bname in ALIAS_TO_CANONICAL.items():
        if alias not in columns:
            continue
        sym = get_sym("240x320", alias)
        if not sym:
            continue
        macros = board_macros.get(bname, {})

        # RP2350 without PSRAM cannot hold 240x320
        if "rp2350" in bname or bname == "pico2":
            if bname in ("pico2", "rp2350-usb-a"):
                if sym != "✕":
                    problems.append(
                        f"   {bname} ({alias}): PSRAM が無く SRAM 520KB では 240x320 を確保できませんが、FEATURES.md では {sym} になっています"
                    )
            elif bname == "rp2350b-mini-a":
                if sym == "✕":
                    problems.append(
                        f"   {bname} ({alias}): 8MB PSRAM 搭載機ですが 240x320 が ✕ になっています"
                    )

        # ESP32-S3 boards with 8MB PSRAM
        if bname in ("esp32s3-nano", "yd-esp32-23"):
            if sym == "✕":
                problems.append(
                    f"   {bname} ({alias}): 8MB PSRAM 搭載機ですが 240x320 が ✕ になっています"
                )

    # Check rule: Audio
    for alias, bname in ALIAS_TO_CANONICAL.items():
        if alias not in columns:
            continue
        sym = get_sym("音", alias)
        if not sym:
            continue
        macros = board_macros.get(bname, {})

        # If header declares VKVM_HAS_AUDIO 1, doc must not say ✕
        if macros.get("VKVM_HAS_AUDIO") == 1:
            if sym == "✕":
                problems.append(
                    f"   {bname} ({alias}): ヘッダで VKVM_HAS_AUDIO=1 ですが、FEATURES.md では ✕ になっています"
                )

        # Hardware constraints:
        if bname == "rp2350b-mini-a" and sym != "✕":
            problems.append(
                f"   {bname} ({alias}): 偶数 GPIO のみ露出のため標準配線では音非対応のはずですが、FEATURES.md では {sym} になっています"
            )
        if bname == "rp2350-usb-a" and sym != "✕":
            problems.append(
                f"   {bname} ({alias}): 2MB フラッシュ制約のため音非対応のはずですが、FEATURES.md では {sym} になっています"
            )

    # Check rule: AMS
    for alias, bname in ALIAS_TO_CANONICAL.items():
        if alias not in columns:
            continue
        sym = get_sym("AMS", alias)
        if not sym:
            continue
        if bname == "rp2350-usb-a" and sym != "✕":
            problems.append(
                f"   {bname} ({alias}): 2MB フラッシュおよびピン制約のため AMS 非対応のはずですが、FEATURES.md では {sym} になっています"
            )

    return problems


def main():
    root = sys.argv[1] if len(sys.argv) > 1 else "."
    problems = check(root)
    if problems:
        print("\n".join(problems))
        return 1
    print("   (整合性OK)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
