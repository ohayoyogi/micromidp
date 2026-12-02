#!/usr/bin/env -S uv run --script --no-build
# /// script
# requires-python = ">=3.12,<3.13"
# dependencies = ["littlefs-python==0.19.0"]
# ///
"""Replace the application in a prepared microMIDP image kit; never flash a device."""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import shutil
import struct
import subprocess
import sys
import tempfile
import zipfile
from pathlib import Path, PurePosixPath

from littlefs import LittleFS, UserContext

# The image kit is checked against a file manifest, so importing kjx must not leave a
# __pycache__ beside it.
sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parent))
import kjx  # noqa: E402

MAGIC0, MAGIC1, MAGIC_END = 0x0A324655, 0x9E5D5157, 0x0AB16F30
ABSOLUTE_FAMILY = 0xE48BFF57
MAX_FLASH = 32 * 1024 * 1024


class ImageError(ValueError):
    pass


def inside(base: Path, name: str) -> Path:
    if not isinstance(name, str) or not name or "\\" in name or ":" in name:
        raise ImageError(f"invalid package path: {name!r}")
    rel = PurePosixPath(name)
    if rel.is_absolute() or ".." in rel.parts:
        raise ImageError(f"path escapes package: {name!r}")
    path = base.joinpath(*rel.parts)
    if not path.resolve().is_relative_to(base.resolve()):
        raise ImageError(f"path escapes package: {name!r}")
    return path


def atomic_write(output: Path, data: bytes) -> None:
    output.parent.mkdir(parents=True, exist_ok=True)
    fd, name = tempfile.mkstemp(prefix=".micromidp-", dir=output.parent)
    try:
        with os.fdopen(fd, "wb") as stream:
            stream.write(data)
        os.replace(name, output)
    finally:
        Path(name).unlink(missing_ok=True)


def checked_size(value: int, label: str) -> int:
    if type(value) is not int or not 0 < value <= MAX_FLASH or value % 4096:
        raise ImageError(f"{label} must be a positive multiple of 4096, <= {MAX_FLASH}")
    return value


def check_tree(root: Path) -> None:
    if not root.is_dir():
        raise ImageError(f"missing filesystem directory: {root}")
    for path in root.rglob("*"):
        if path.is_symlink() or not (path.is_file() or path.is_dir()):
            raise ImageError(f"unsupported filesystem entry: {path}")


def make_littlefs(source: Path, output: Path, size: int) -> None:
    check_tree(source)
    checked_size(size, "littlefs size")
    if output.resolve().is_relative_to(source.resolve()):
        raise ImageError("filesystem output must be outside its source tree")
    context = UserContext(buffer=bytearray(b"\xff" * size))
    # microMIDP: explicit geometry and disk version match lfs_flash.c. Avoid relying on
    # wrapper defaults or autoformat after a failed mount of an erased buffer.
    fs = LittleFS(context=context, mount=False, block_size=4096,
                  block_count=size // 4096, read_size=256, prog_size=256,
                  cache_size=256, lookahead_size=32, block_cycles=500,
                  disk_version=0x00020001)
    mounted = False
    try:
        fs.format()
        fs.mount()
        mounted = True
        for path in sorted(source.rglob("*")):
            target = "/" + path.relative_to(source).as_posix()
            if path.is_dir():
                fs.mkdir(target)
            else:
                with path.open("rb") as inp, fs.open(target, "wb") as out:
                    shutil.copyfileobj(inp, out)
        fs.unmount()
        mounted = False
    except Exception as exc:
        raise ImageError(f"cannot build littlefs image: {exc}") from exc
    finally:
        if mounted:
            fs.unmount()
    atomic_write(output, context.buffer)


def jar_identity(jar: Path) -> str:
    try:
        with zipfile.ZipFile(jar) as archive:
            if archive.testzip():
                raise ImageError("JAR contains a corrupt entry")
            raw = archive.read("META-INF/MANIFEST.MF").decode("utf-8")
            raw = raw.replace("\r\n", "\n").replace("\r", "\n").split("\n\n", 1)[0]
            lines = []
            for line in raw.splitlines():
                if line.startswith(" ") and lines:
                    lines[-1] += line[1:]
                else:
                    lines.append(line)
            attrs = dict(line.split(": ", 1) for line in lines if ": " in line)
            for key in ("MIDlet-Name", "MIDlet-Version", "MIDlet-Vendor", "MIDlet-1",
                        "MicroEdition-Profile", "MicroEdition-Configuration"):
                if not attrs.get(key):
                    raise ImageError(f"JAR manifest missing {key}")
            if attrs["MicroEdition-Profile"] != "MIDP-2.0" or attrs["MicroEdition-Configuration"] not in ("CLDC-1.0", "CLDC-1.1"):
                raise ImageError("expected a CLDC 1.0/1.1, MIDP 2.0 JAR")
            entry = attrs["MIDlet-1"].split(",")
            if len(entry) != 3 or entry[2].strip().replace(".", "/") + ".class" not in archive.namelist():
                raise ImageError("MIDlet-1 does not name a class in the JAR")
            classes = [name for name in archive.namelist() if name.endswith(".class")]
            # Same heuristic as build-content.sh; this is not full bytecode verification.
            if not any(b"StackMap" in archive.read(name) for name in classes):
                raise ImageError("JAR has no CLDC StackMap marker; preverify it before use")
            return attrs["MIDlet-Name"]
    except (zipfile.BadZipFile, KeyError, UnicodeError) as exc:
        raise ImageError(f"invalid MIDlet JAR: {exc}") from exc


def uf2_blocks(path: Path) -> list[bytes]:
    # UF2 flags from the format specification.  RP SDK/picotool output may
    # carry extension tags in addition to the family ID; these bytes must be
    # retained when the firmware stream is renumbered below.
    uf2_flag_not_main_flash = 0x00000001
    uf2_flag_family_id = 0x00002000
    uf2_flag_extensions = 0x00008000
    allowed_flags = (uf2_flag_not_main_flash | uf2_flag_family_id |
                     uf2_flag_extensions)

    def validate_extensions(block: bytes, payload_size: int, flags: int) -> None:
        if not flags & uf2_flag_extensions:
            return
        data_end = 476
        cursor = (payload_size + 3) & ~3
        while cursor + 4 <= data_end:
            tag_size = block[32 + cursor]
            tag_type = block[33 + cursor:36 + cursor]
            if tag_size == 0:
                if tag_type != b"\0\0\0":
                    raise ImageError("invalid UF2 extension terminator")
                return
            if tag_size < 4 or cursor + tag_size > data_end:
                raise ImageError("invalid UF2 extension tag")
            cursor += (tag_size + 3) & ~3
        raise ImageError("UF2 extension tags missing terminator")

    data = path.read_bytes()
    if not data or len(data) % 512:
        raise ImageError("firmware is not a complete UF2")
    blocks = [data[i:i + 512] for i in range(0, len(data), 512)]
    for block in blocks:
        magic0, magic1, flags, address, size, _, _, _ = struct.unpack_from("<8I", block)
        if (magic0, magic1) != (MAGIC0, MAGIC1) or struct.unpack_from("<I", block, 508)[0] != MAGIC_END or not 0 < size <= 476:
            raise ImageError("invalid UF2 block")
        if not flags & uf2_flag_family_id or flags & ~allowed_flags:
            raise ImageError("unsupported UF2 flags; expected family-ID blocks")
        if address + size > 0x100000000:
            raise ImageError("UF2 address overflow")
        validate_extensions(block, size, flags)
    return blocks


def merge_uf2(program: Path, filesystem: Path, address: int, output: Path) -> None:
    blocks = uf2_blocks(program)
    data = filesystem.read_bytes()
    for block in blocks:
        flags, start, size = struct.unpack_from("<3I", block, 8)
        if not flags & 1 and start < address + len(data) and address < start + size:
            raise ImageError("firmware overlaps filesystem")
    for off in range(0, len(data), 256):
        payload = data[off:off + 256].ljust(256, b"\xff")
        block = struct.pack("<8I", MAGIC0, MAGIC1, 0x2000, address + off, 256, 0, 0, ABSOLUTE_FAMILY)
        blocks.append(block + payload.ljust(476, b"\0") + struct.pack("<I", MAGIC_END))
    result = bytearray()
    for index, block in enumerate(blocks):
        block = bytearray(block)
        # Preserve firmware payload, flags, family and padding; only renumber the stream.
        struct.pack_into("<2I", block, 20, index, len(blocks))
        result.extend(block)
    atomic_write(output, result)


def metadata(base: Path) -> dict:
    path = base / "image.json"
    if not path.is_file():
        raise ImageError("no image.json: use an image kit from a newly prepared package")
    meta = json.loads(path.read_text(encoding="utf-8"))
    if not isinstance(meta, dict) or meta.get("schema") != 1:
        raise ImageError("unsupported image kit schema")
    if meta.get("target") not in ("rp2350", "esp32s3") or meta.get("boot_mode") not in ("midlet", "ams"):
        raise ImageError("invalid target or boot mode")
    hashes = meta.get("files")
    if not isinstance(hashes, dict) or not hashes:
        raise ImageError("image kit has no file checksums")
    actual = {p.relative_to(base).as_posix() for p in base.rglob("*") if p.is_file() and p != path}
    if actual != set(hashes):
        raise ImageError("image kit files differ from its manifest; use the original kit")
    check_tree(base)
    for name, digest in hashes.items():
        if hashlib.sha256(inside(base, name).read_bytes()).hexdigest() != digest:
            raise ImageError(f"image kit checksum mismatch: {name}")
    return meta


def stage_template(base: Path, meta: dict, content: Path, work: Path) -> Path:
    source = base / "filesystem"
    check_tree(source)
    stage = work / "filesystem"
    shutil.copytree(source, stage)
    root = stage / "vkvm" if meta["target"] == "rp2350" else stage
    if not (root / "lib/jwc_properties.ini").is_file():
        raise ImageError("image kit lacks MIDP system data")
    name = "app.kjx" if content.suffix.lower() == ".kjx" else "app.jar"
    shutil.copyfile(content, root / name)
    if meta["boot_mode"] == "ams":
        (root / "apps.txt").write_text(name + "\n", encoding="utf-8")
    return stage


def kit_supports_kddip(base: Path, meta: dict) -> bool:
    if meta.get("kddip") is True:
        return True
    source = base / "filesystem"
    if meta["target"] == "rp2350":
        source /= "vkvm"
    properties = source / "lib/jwc_properties.ini"
    if properties.is_file():
        for line in properties.read_bytes().splitlines():
            key, _, value = line.partition(b"=")
            if key.strip() == b"microedition.profiles":
                return any(profile.startswith(b"KDDIP-") for profile in value.split())
    return False


def build(base: Path, content: Path, output: Path) -> None:
    if output.exists() or output.resolve() == content.resolve() or output.resolve().is_relative_to(base.resolve()):
        raise ImageError("choose a new output path outside the image kit")
    meta = metadata(base)
    if content.suffix.lower() == ".kjx":
        container = kjx.read(content)
        for warning in container.warnings:
            print(f"make-image: kjx: {warning}", file=sys.stderr)
        if kit_supports_kddip(base, meta):
            build_image(base, meta, content, output)
            return
        print("make-image: kjx: warning: this image kit does not include KDDIP; "
              "applications requiring KDDI APIs will not start on plain MIDP firmware",
              file=sys.stderr)
        with tempfile.TemporaryDirectory(prefix="micromidp-kjx-") as td:
            _, jar = kjx.extract(container, Path(td))
            jar_identity(jar)
            build_image(base, meta, jar, output)
        return
    jar_identity(content)
    build_image(base, meta, content, output)


def build_image(base: Path, meta: dict, content: Path, output: Path) -> None:
    flash_size = checked_size(meta["flash_size"], "flash size")
    fs_size = checked_size(meta["storage"]["size"], "storage size")
    offset = meta["storage"]["offset"]
    if type(offset) is not int or offset < 0 or offset % 4096 or offset + fs_size > flash_size:
        raise ImageError("storage lies outside flash or is not block-aligned")
    with tempfile.TemporaryDirectory(prefix="micromidp-image-") as td:
        work = Path(td)
        stage = stage_template(base, meta, content, work)
        filesystem = work / "filesystem.bin"
        if meta["target"] == "rp2350":
            make_littlefs(stage, filesystem, fs_size)
            merge_uf2(base / "firmware.uf2", filesystem, 0x10000000 + offset, output)
        else:
            spiffs = meta["storage"]["spiffs"]
            args = [sys.executable, str(base / "tools/spiffsgen.py"), str(fs_size), str(stage), str(filesystem)]
            for key in ("page-size", "obj-name-len", "meta-len"):
                value = spiffs[key]
                if type(value) is not int or value < 0:
                    raise ImageError(f"invalid SPIFFS {key}")
                args += ["--" + key, str(value)]
            for key in ("magic", "magic-len"):
                if type(spiffs[key]) is not bool:
                    raise ImageError(f"invalid SPIFFS {key}")
                args += [("--use-" if spiffs[key] else "--no-") + key]
            regions = meta["regions"]
            if not regions:
                raise ImageError("no firmware regions")
            image = bytearray(b"\xff" * flash_size)
            occupied = [(offset, offset + fs_size)]
            for region in regions:
                data = inside(base, region["file"]).read_bytes()
                start = region["offset"]
                if type(start) is not int or start < 0 or start + len(data) > flash_size:
                    raise ImageError("firmware region outside flash")
                if any(start < end and begin < start + len(data) for begin, end in occupied):
                    raise ImageError("overlapping firmware/storage regions")
                occupied.append((start, start + len(data)))
                image[start:start + len(data)] = data
            subprocess.run(args, check=True)
            data = filesystem.read_bytes()
            if len(data) != fs_size:
                raise ImageError("SPIFFS generator returned the wrong image size")
            image[offset:offset + fs_size] = data
            end = (max(end for _, end in occupied) + 4095) & ~4095
            atomic_write(output, image[:end])


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--base", type=Path, help="prepared image-kit directory")
    parser.add_argument("--jar", type=Path, help="preverified MIDlet JAR or KJX container")
    parser.add_argument("--output", type=Path, help="new UF2/BIN outside the image kit")
    parser.add_argument("--root", type=Path, help=argparse.SUPPRESS)
    parser.add_argument("--filesystem", type=Path, help=argparse.SUPPRESS)
    parser.add_argument("--size", type=int, help=argparse.SUPPRESS)
    args = parser.parse_args(argv)
    try:
        if args.root and args.filesystem and args.size:
            make_littlefs(args.root, args.filesystem, args.size)
        elif args.base and args.jar and args.output:
            build(args.base.resolve(), args.jar.resolve(), args.output.resolve())
            # Logging must not turn a successful write into an encoding failure on Windows.
            encoding = sys.stdout.encoding or "utf-8"
            display = str(args.output).encode(encoding, "backslashreplace").decode(encoding)
            print(f"Created {display}. Flashing this image resets applications and save data.")
        else:
            parser.error("use --base, --jar and --output")
        return 0
    except (OSError, ValueError, KeyError, TypeError, subprocess.CalledProcessError) as exc:
        print(f"make-image: {exc}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
