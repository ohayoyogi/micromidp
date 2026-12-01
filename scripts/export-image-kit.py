#!/usr/bin/env python3
"""Export matching build artifacts for tools/make-image.py (no firmware compilation)."""
import argparse
import hashlib
import json
import shutil
import shlex
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def copy_file(source, destination):
    destination.parent.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(source, destination)


def clean_template(source, destination, boot):
    if not (source / "lib/jwc_properties.ini").is_file():
        raise ValueError("missing lib/jwc_properties.ini in filesystem source")
    for path in source.rglob("*"):
        if path.is_symlink():
            raise ValueError(f"symlink in template: {path}")
    shutil.copytree(source / "lib", destination / "lib")
    if boot == "ams":
        if not (source / "appdb/_main.ks").is_file() or not (source / "lib/manager.jad").is_file():
            raise ValueError("AMS template needs appdb/_main.ks and lib/manager.jad")
        for path in sorted((source / "appdb").glob("*")):
            if path.suffix == ".png" or path.name == "_main.ks":
                copy_file(path, destination / "appdb" / path.name)


def spiffs_config(path):
    values = {}
    for line in path.read_text(encoding="utf-8").splitlines():
        if line.startswith("CONFIG_") and "=" in line:
            key, value = line.split("=", 1)
            values[key] = value
        elif line.startswith("# CONFIG_") and line.endswith(" is not set"):
            values[line[2:-11]] = "n"
    # These match ESP-IDF v5.3 components/spiffs/project_include.cmake.
    fields = {"page-size": "PAGE_SIZE", "obj-name-len": "OBJ_NAME_LEN", "meta-len": "META_LENGTH"}
    config = {key: int(values["CONFIG_SPIFFS_" + name]) for key, name in fields.items()}
    for key, name in (("magic", "USE_MAGIC"), ("magic-len", "USE_MAGIC_LENGTH")):
        value = values["CONFIG_SPIFFS_" + name]
        if value not in ("y", "n"):
            raise ValueError(f"invalid SPIFFS {name}")
        config[key] = value == "y"
    return config


def export(args):
    destination = args.output.resolve()
    if destination.exists():
        raise ValueError(f"image kit already exists: {destination}")
    destination.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="image-kit-", dir=destination.parent) as td:
        kit = Path(td) / "kit"
        kit.mkdir()
        meta = {"schema": 1, "target": args.target, "board": args.board, "boot_mode": args.boot_mode}
        copy_file(ROOT / "tools/make-image.py", kit / "tools/make-image.py")
        copy_file(ROOT / "tools/kjx.py", kit / "tools/kjx.py")
        copy_file(ROOT / "docs/CUSTOM-IMAGE.md", kit / "README.md")
        copy_file(ROOT / "LICENSE", kit / "LICENSES/micromidp-GPL-2.0.txt")
        if args.target == "rp2350":
            meta.update(flash_size=args.flash_size,
                        storage={"offset": args.fs_offset, "size": args.fs_size})
            if not all(type(n) is int and n > 0 and n % 4096 == 0 for n in (args.flash_size, args.fs_offset, args.fs_size)) or args.fs_offset + args.fs_size > args.flash_size:
                raise ValueError("invalid RP2350 geometry")
            copy_file(args.firmware, kit / "firmware.uf2")
            clean_template(args.filesystem_root / "vkvm", kit / "filesystem/vkvm", args.boot_mode)
        else:
            tokens = shlex.split((args.build / "flash_args").read_text(encoding="utf-8"))
            flash = tokens[tokens.index("--flash_size") + 1]
            if flash not in ("4MB", "8MB", "16MB", "32MB"):
                raise ValueError(f"unsupported flash size: {flash}")
            meta["flash_size"] = int(flash[:-2]) * 1024 * 1024
            regions = []
            storage = None
            index = 0
            while index < len(tokens):
                token = tokens[index]
                if token.startswith("0x"):
                    offset = int(token, 16)
                    name = tokens[index + 1]
                    path = (args.build / name).resolve()
                    if not path.is_relative_to(args.build.resolve()):
                        raise ValueError("flash_args references outside the build directory")
                    if path.name == "storage.bin":
                        if storage is not None:
                            raise ValueError("multiple storage partitions")
                        storage = {"offset": offset, "size": path.stat().st_size,
                                   "spiffs": spiffs_config(args.sdkconfig)}
                    else:
                        relative = "firmware/" + path.relative_to(args.build.resolve()).as_posix()
                        copy_file(path, kit / relative)
                        regions.append({"offset": offset, "file": relative})
                    index += 2
                else:
                    index += 1
            if storage is None or len(regions) < 3:
                raise ValueError("expected storage, bootloader, partition table and application in flash_args")
            meta.update(regions=regions, storage=storage)
            clean_template(args.filesystem_root, kit / "filesystem", args.boot_mode)
            copy_file(args.spiffsgen, kit / "tools/spiffsgen.py")
            copy_file(args.idf_license, kit / "LICENSES/esp-idf-Apache-2.0.txt")
            meta["spiffs_generator_source"] = args.idf_version
        meta["files"] = {path.relative_to(kit).as_posix(): hashlib.sha256(path.read_bytes()).hexdigest()
                         for path in sorted(kit.rglob("*")) if path.is_file()}
        (kit / "image.json").write_text(json.dumps(meta, indent=2) + "\n", encoding="utf-8")
        kit.rename(destination)
    # Redirected Windows stdout may use cp1252 even when paths contain Japanese.
    encoding = sys.stdout.encoding or "utf-8"
    display = str(destination).encode(encoding, "backslashreplace").decode(encoding)
    print(f"Image kit: {display}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--target", choices=("rp2350", "esp32s3"), required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--filesystem-root", type=Path, required=True)
    parser.add_argument("--board", required=True)
    parser.add_argument("--boot-mode", choices=("midlet", "ams"), required=True)
    parser.add_argument("--firmware", type=Path)
    parser.add_argument("--flash-size", type=int)
    parser.add_argument("--fs-offset", type=int)
    parser.add_argument("--fs-size", type=int)
    parser.add_argument("--build", type=Path)
    parser.add_argument("--sdkconfig", type=Path)
    parser.add_argument("--spiffsgen", type=Path)
    parser.add_argument("--idf-license", type=Path)
    parser.add_argument("--idf-version")
    args = parser.parse_args()
    try:
        export(args)
    except (OSError, ValueError, KeyError, TypeError, IndexError) as exc:
        parser.exit(2, f"export-image-kit: {exc}\n")


if __name__ == "__main__":
    main()
