#!/usr/bin/env python3
"""Print the settings a firmware build actually holds, as key=value lines.

usage: probe-firmware.py <target> <build>/compile_commands.json <source root>

target is rp2350 or esp32s3. The values are what the preprocessor resolves inside the
target's main.c and panel.c with the build's own flags -- on RP2350 the same macros the
boot banner prints -- so a header that redefines what CMake passed is reported as the
header's value, which is the one the firmware runs with.

For esp32s3 run it inside the ESP-IDF container, where the compiler and the /work paths
in compile_commands.json exist.
"""
import ast
import json
import operator
import os
import re
import shlex
import subprocess
import sys
import tempfile

PROBES = {
    "rp2350": {
        "targets/rp2350/src/main.c": {
            "board": "VKVM_BOARD_NAME",
            "rev": "VKVM_BUILD_REV",
            "canvas_w": "SCREEN_W",
            "canvas_h": "SCREEN_H",
            "heap_kb": "VKVM_HEAP_KB",
            "pool_kb": "VKVM_POOL_KB",
            "flash_kb": "VKVM_FLASH_KB",
            "fs_offset_kb": "(VKVM_FS_OFFSET / 1024)",
            "audio": "VKVM_HAS_AUDIO",
        },
        "targets/rp2350/src/panel.c": {
            "panel": "PANEL_NAME",
            "panel_hz": "PANEL_BAUD",
        },
    },
    # No build banner and no VKVM_BUILD_REV on this target; the package names the commit.
    "esp32s3": {
        "targets/esp32s3/main/main.c": {
            "board": "VKVM_BOARD_NAME",
            "canvas_w": "SCREEN_W",
            "canvas_h": "SCREEN_H",
            "heap_kb": "VKVM_HEAP_KB",
            "pool_kb": "VKVM_POOL_KB",
            "audio": "VKVM_HAS_AUDIO",
            "keypad": "VKVM_HAS_KEYPAD",
        },
        "targets/esp32s3/main/panel.c": {
            "panel": "PANEL_NAME",
            "panel_hz": "PANEL_BAUD",
        },
    },
}

OPS = {ast.Add: operator.add, ast.Sub: operator.sub, ast.Mult: operator.mul,
       ast.FloorDiv: operator.floordiv, ast.Div: operator.floordiv,
       ast.Mod: operator.mod, ast.LShift: operator.lshift, ast.RShift: operator.rshift}


def evaluate(text):
    text = text.strip()
    if text.startswith('"'):
        return "".join(ast.literal_eval(s) for s in re.findall(r'"(?:[^"\\]|\\.)*"', text))
    text = re.sub(r"\b(0x[0-9a-fA-F]+|\d+)[uUlL]+\b", r"\1", text)
    # Integer casts are the only other thing these macros carry.
    text = re.sub(r"\(\s*(?:unsigned|signed|int|long|uint32_t|int32_t|size_t)\s*\)", "", text)

    def ev(node):
        if isinstance(node, ast.Expression):
            return ev(node.body)
        if isinstance(node, ast.Constant) and isinstance(node.value, int):
            return node.value
        if isinstance(node, ast.BinOp) and type(node.op) in OPS:
            return OPS[type(node.op)](ev(node.left), ev(node.right))
        if isinstance(node, ast.UnaryOp) and isinstance(node.op, ast.USub):
            return -ev(node.operand)
        raise ValueError(f"cannot evaluate {text!r}")

    return ev(ast.parse(text, mode="eval"))


def command_for(commands, source):
    for entry in commands:
        if os.path.realpath(os.path.join(entry["directory"], entry["file"])) == source:
            args = entry.get("arguments") or shlex.split(entry["command"])
            return entry["directory"], args
    sys.exit(f"{source} is not in compile_commands.json")


def probe(commands, source, macros):
    directory, args = command_for(commands, source)
    keep, skip = [], False
    for a in args:
        if skip:
            skip = False
            continue
        if a in ("-o", "-MF", "-MT", "-MQ"):
            skip = True
            continue
        if a in ("-c", "-MD", "-MMD") or os.path.realpath(os.path.join(directory, a)) == source:
            continue
        keep.append(a)
    with tempfile.NamedTemporaryFile("w", suffix=".c", delete=False) as f:
        f.write(f'#include "{source}"\n')
        for key, macro in macros.items():
            f.write(f"@@{key}@@ {macro}\n")
        f.write('#ifdef VKVM_BOOT_AMS\n@@boot@@ "ams"\n#else\n@@boot@@ "midlet"\n#endif\n')
        probe_c = f.name
    try:
        out = subprocess.run(keep + ["-E", "-P", probe_c], cwd=directory, check=True,
                             stdout=subprocess.PIPE, universal_newlines=True).stdout
    finally:
        os.unlink(probe_c)
    found = {}
    for line in out.splitlines():
        m = re.match(r"\s*@@(\w+)@@\s*(.*)$", line)
        if m:
            found[m.group(1)] = evaluate(m.group(2))
    return found


def main():
    target, ccj, root = sys.argv[1], sys.argv[2], sys.argv[3]
    commands = json.load(open(ccj))
    values = {}
    for rel, macros in PROBES[target].items():
        values.update(probe(commands, os.path.realpath(os.path.join(root, rel)), macros))
    values["canvas"] = f"{values.pop('canvas_w')}x{values.pop('canvas_h')}"
    values["audio"] = "on" if values["audio"] else "off"
    if "keypad" in values:
        values["keypad"] = "mcp23017" if values["keypad"] else "none"
    for key in sorted(values):
        print(f"{key}={values[key]}")


if __name__ == "__main__":
    main()
