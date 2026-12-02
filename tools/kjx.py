#!/usr/bin/env python3
"""Validate a KDDI .kjx container and extract its JAD and JAR. Standard library only.

    kjx.py info    FILE              print the header, JAD attributes and diagnostics
    kjx.py extract FILE OUTPUT_DIR   write NAME.jad (UTF-8) and NAME.jar

Layout, as read by J2ME-Loader (AppInstaller.parseKjx) and reproduced by the fixtures in
tests/test_kjx.py. Integers are big-endian:

    "KJX"  start_jad_pos:u8  name_len:u8  name  jad_len:u16  jad_name_len:u8  jad_name
    jad[jad_len]  jar (the rest of the file)

Not covered: the distribution checksum some containers carry. Its position and algorithm are
not documented anywhere this project can cite, so it is never verified; see docs/KJX.md.
Bytes after the ZIP end-of-central-directory record are reported as `trailer` and dropped
from the normalized JAR; their length is not assumed to be constant.
"""
from __future__ import annotations

import argparse
import json
import os
import re
import struct
import sys
import tempfile
import zipfile
from dataclasses import dataclass, field
from io import BytesIO
from pathlib import Path, PurePosixPath
from typing import List, Optional, Tuple

MAGIC = b"KJX"
ZIP_LOCAL = b"PK\x03\x04"
ZIP_EOCD = b"PK\x05\x06"
EOCD_SIZE = 22
MAX_COMMENT = 0xFFFF
MAX_JAR = 64 * 1024 * 1024
MAX_ENTRIES = 65535
JAD_ENCODING = "cp932"  # Shift_JIS as used on Japanese handsets


class KjxError(ValueError):
    """`kind` separates a format this tool does not handle from a damaged container."""

    def __init__(self, kind: str, code: str, message: str) -> None:
        super().__init__(f"{code}: {message}")
        self.kind = kind  # "unsupported" or "corrupt"
        self.code = code
        self.message = message


def unsupported(code: str, message: str) -> KjxError:
    return KjxError("unsupported", code, message)


def corrupt(code: str, message: str) -> KjxError:
    return KjxError("corrupt", code, message)


# Describe the JAR file itself, so they are not application attributes.
JAD_ONLY = ("MIDlet-Jar-URL", "MIDlet-Jar-Size")
MANIFEST = "META-INF/MANIFEST.MF"


def _manifest_main_section(text: str) -> Tuple[List[Tuple[str, str]], str]:
    """Split a manifest into the main section's attributes and the sections after it."""
    text = text.replace("\r\n", "\n").replace("\r", "\n")
    main, sep, rest = text.partition("\n\n")
    attrs: List[Tuple[str, str]] = []
    for line in main.split("\n"):
        if line.startswith(" ") and attrs:
            attrs[-1] = (attrs[-1][0], attrs[-1][1] + line[1:])
        elif line.strip():
            key, _, value = line.partition(":")
            attrs.append((key.strip(), value.strip()))
    return attrs, rest


def _manifest_line(key: str, value: str) -> str:
    """One attribute, wrapped at 72 bytes per line without splitting a UTF-8 character."""
    out, line, size = [], "", 0
    for ch in f"{key}: {value}":
        width = len(ch.encode("utf-8"))
        if size + width > 72:
            out.append(line)
            line, size = " ", 1
        line += ch
        size += width
    out.append(line)
    return "\r\n".join(out) + "\r\n"


def merge_jad_into_jar(jar: bytes, attributes: List[Tuple[str, str]]) -> bytes:
    """Return `jar` with the JAD's attributes written into its manifest's main section.

    A handset reads MIDlet-X-* and the like through getAppProperty from the JAD as well as
    the manifest, and the JAD wins when both name an attribute. This installer reads the JAR
    only, so the JAD's values are moved into the JAR. Entries other than the manifest are
    copied unchanged.
    """
    merged = [(k, v) for k, v in attributes if k not in JAD_ONLY]
    source = zipfile.ZipFile(BytesIO(jar))
    try:
        text = source.read(MANIFEST).decode("utf-8") if MANIFEST in source.namelist() \
            else "Manifest-Version: 1.0\n"
    except UnicodeDecodeError:
        raise corrupt("BAD_JAR", "META-INF/MANIFEST.MF is not valid UTF-8") from None
    main, rest = _manifest_main_section(text)
    index = {k: i for i, (k, _) in enumerate(main)}
    for key, value in merged:
        if key in index:
            main[index[key]] = (key, value)
        else:
            index[key] = len(main)
            main.append((key, value))
    manifest = "".join(_manifest_line(k, v) for k, v in main) + "\r\n" + rest.replace("\n", "\r\n")
    out = BytesIO()
    with zipfile.ZipFile(out, "w") as target:
        target.writestr(zipfile.ZipInfo(MANIFEST, (1980, 1, 1, 0, 0, 0)), manifest.encode("utf-8"),
                        zipfile.ZIP_DEFLATED)
        for info in source.infolist():
            if info.filename != MANIFEST:
                target.writestr(info, source.read(info.filename), info.compress_type)
    return out.getvalue()


@dataclass
class Kjx:
    start_jad_pos: int
    kjx_name: str
    jad_name: str
    jad_text: str
    attributes: List[Tuple[str, str]]
    jar: bytes  # normalized: local headers through the end-of-central-directory record
    raw_jar_length: int
    trailer: bytes
    warnings: List[str] = field(default_factory=list)

    def attribute(self, key: str) -> Optional[str]:
        for name, value in self.attributes:
            if name == key:
                return value
        return None

    def installable_jar(self) -> bytes:
        """The normalized JAR with the JAD's attributes merged into its manifest."""
        return merge_jad_into_jar(self.jar, self.attributes)

    def normalized_jad(self) -> bytes:
        """The extracted JAD, with metadata pointing at its sibling JAR."""
        size = len(self.installable_jar())
        extracted_jar = self.jad_name[:-4] + ".jar"
        lines = []
        seen_size = False
        seen_url = False
        for key, value in self.attributes:
            if key == "MIDlet-Jar-Size":
                value, seen_size = str(size), True
            elif key == "MIDlet-Jar-URL":
                value, seen_url = extracted_jar, True
            lines.append(f"{key}: {value}")
        if not seen_size:
            lines.append(f"MIDlet-Jar-Size: {size}")
        if not seen_url:
            lines.append(f"MIDlet-Jar-URL: {extracted_jar}")
        return ("\r\n".join(lines) + "\r\n").encode("utf-8")

    def summary(self) -> dict:
        return {
            "kjx_name": self.kjx_name,
            "jad_name": self.jad_name,
            "start_jad_pos": self.start_jad_pos,
            "jad_length": len(self.jad_text.encode(JAD_ENCODING)),
            "jar_length_in_container": self.raw_jar_length,
            "jar_length_normalized": len(self.jar),
            "trailer_length": len(self.trailer),
            "attributes": [list(pair) for pair in self.attributes],
            "warnings": list(self.warnings),
        }


class _Reader:
    def __init__(self, data: bytes) -> None:
        self.data, self.pos = data, 0

    def take(self, count: int, what: str) -> bytes:
        if count < 0 or self.pos + count > len(self.data):
            raise corrupt("TRUNCATED", f"{what} needs {count} bytes at offset {self.pos}, "
                                        f"but the file has {len(self.data) - self.pos} left")
        chunk = self.data[self.pos:self.pos + count]
        self.pos += count
        return chunk

    def rest(self) -> bytes:
        chunk = self.data[self.pos:]
        self.pos = len(self.data)
        return chunk


def _file_name(raw: bytes, what: str) -> str:
    try:
        name = raw.decode(JAD_ENCODING)
    except UnicodeDecodeError:
        raise corrupt("BAD_NAME", f"{what} is not valid Shift_JIS") from None
    if not name or name in (".", "..") or any(c in name for c in '/\\:\x00') or \
            any(ord(c) < 0x20 or ord(c) == 0x7F for c in name):
        raise corrupt("BAD_NAME", f"{what} is not a plain file name: {name!r}")
    return name


def parse_attributes(text: str) -> List[Tuple[str, str]]:
    """JAD lines `Key: value`. Blank lines are skipped; a line without a colon is an error."""
    attrs: List[Tuple[str, str]] = []
    for number, line in enumerate(re.split(r"\r\n|\r|\n", text), 1):
        if not line.strip():
            continue
        key, sep, value = line.partition(":")
        if not sep or not key.strip():
            raise corrupt("BAD_JAD", f"JAD line {number} is not `Key: value`")
        attrs.append((key.strip(), value.strip()))
    return attrs


def _find_eocd(jar: bytes) -> Tuple[int, int]:
    """Return (offset, end) of the end-of-central-directory record that describes `jar`.

    The record does not have to be at the end of the file, so the search runs from the end
    and accepts the first record whose comment fits and whose directory lies just before it.
    """
    low = max(0, len(jar) - EOCD_SIZE - MAX_COMMENT)
    pos = len(jar) - EOCD_SIZE
    problem = "no end-of-central-directory record"
    while pos >= low:
        pos = jar.rfind(ZIP_EOCD, low, pos + 4)
        if pos < 0:
            break
        (_, _, _, entries_here, entries, cd_size, cd_offset, comment_len) = \
            struct.unpack("<4s4H2IH", jar[pos:pos + EOCD_SIZE])
        end = pos + EOCD_SIZE + comment_len
        if end > len(jar):
            problem = "the ZIP comment runs past the end of the file"
        elif entries != entries_here or cd_offset + cd_size > pos:
            problem = "the central directory does not lie before its end record"
        elif entries == 0:
            problem = "the ZIP has no entries"
        else:
            return pos, end
        pos -= 1
    raise corrupt("BAD_JAR", problem)


def normalize_jar(jar: bytes) -> Tuple[bytes, bytes]:
    """Return (normalized JAR, trailer). Raises KjxError for anything that is not a ZIP."""
    if len(jar) > MAX_JAR:
        raise unsupported("TOO_LARGE", f"JAR part is {len(jar)} bytes; the limit is {MAX_JAR}")
    if not jar.startswith(ZIP_LOCAL):
        raise unsupported("NOT_A_JAR", "the part after the JAD does not start with PK\\3\\4")
    _, end = _find_eocd(jar)
    body, trailer = jar[:end], jar[end:]
    try:
        with zipfile.ZipFile(BytesIO(body)) as archive:
            infos = archive.infolist()
            if len(infos) > MAX_ENTRIES:
                raise corrupt("BAD_JAR", "too many entries")
            for info in infos:
                path = PurePosixPath(info.filename)
                if path.is_absolute() or ".." in path.parts or "\\" in info.filename \
                        or ":" in info.filename or "\x00" in info.filename:
                    raise corrupt("PATH_ESCAPE", f"entry name escapes the archive: {info.filename!r}")
            bad = archive.testzip()
            if bad:
                raise corrupt("BAD_JAR", f"entry fails its CRC check: {bad!r}")
    except zipfile.BadZipFile as exc:
        raise corrupt("BAD_JAR", str(exc)) from None
    except NotImplementedError as exc:
        raise unsupported("UNSUPPORTED_ZIP", str(exc)) from None
    return body, trailer


def parse(data: bytes) -> Kjx:
    if data.startswith(ZIP_LOCAL):
        raise unsupported("PLAIN_JAR", "this is a JAR, not a KJX container; use it directly")
    if not data.startswith(MAGIC):
        raise unsupported("NOT_KJX", f"file starts with {data[:4].hex()}, not 'KJX'")
    reader = _Reader(data)
    reader.take(len(MAGIC), "magic")
    start_jad_pos = reader.take(1, "start_jad_pos")[0]
    kjx_name = _file_name(reader.take(reader.take(1, "name length")[0], "KJX file name"),
                          "KJX file name")
    (jad_len,) = struct.unpack(">H", reader.take(2, "JAD length"))
    jad_name = _file_name(reader.take(reader.take(1, "JAD name length")[0], "JAD file name"),
                          "JAD file name")
    if not jad_name.lower().endswith(".jad") or len(jad_name) == 4:
        raise corrupt("BAD_NAME", f"JAD file name does not end in .jad: {jad_name!r}")
    jad_raw = reader.take(jad_len, "JAD")
    try:
        jad_text = jad_raw.decode(JAD_ENCODING)
    except UnicodeDecodeError as exc:
        raise corrupt("JAD_ENCODING", f"JAD is not valid Shift_JIS at byte {exc.start}") from None
    attributes = parse_attributes(jad_text)
    raw_jar = reader.rest()
    if not raw_jar:
        raise corrupt("TRUNCATED", "the file ends after the JAD; there is no JAR")
    jar, trailer = normalize_jar(raw_jar)

    result = Kjx(start_jad_pos, kjx_name, jad_name, jad_text, attributes, jar,
                 len(raw_jar), trailer)
    size = result.attribute("MIDlet-Jar-Size")
    if size is None:
        result.warnings.append("JAD has no MIDlet-Jar-Size")
    elif not size.isdigit():
        result.warnings.append(f"MIDlet-Jar-Size is not a number: {size!r}")
    elif int(size) != len(jar):
        which = "the whole JAR part" if int(size) == len(raw_jar) else "neither the JAR nor the JAR part"
        result.warnings.append(
            f"MIDlet-Jar-Size is {size}, the normalized JAR is {len(jar)} bytes, "
            f"the JAR part is {len(raw_jar)} bytes (the JAD size matches {which}); "
            "the extracted JAD is rewritten to the normalized size")
    if trailer:
        result.warnings.append(f"{len(trailer)} bytes follow the ZIP end record and are excluded "
                               "from the extracted JAR; their meaning is unverified")
    for key in ("MIDlet-Name", "MIDlet-1", "MicroEdition-Profile"):
        if result.attribute(key) is None:
            result.warnings.append(f"JAD has no {key}")
    return result


def read(path: Path) -> Kjx:
    return parse(Path(path).read_bytes())


def extract(kjx: Kjx, out_dir: Path) -> Tuple[Path, Path]:
    """Write NAME.jad and NAME.jar (JAD attributes merged in) under out_dir. Refuses to overwrite.

    NAME comes from a JAD file name that parse() has already checked for separators.
    """
    stem = kjx.jad_name[:-4]
    out_dir = Path(out_dir)
    out_dir.mkdir(parents=True, exist_ok=True)
    targets = (out_dir / (stem + ".jad"), out_dir / (stem + ".jar"))
    for target in targets:
        if target.exists():
            raise FileExistsError(f"{target} already exists")
    for target, payload in zip(targets, (kjx.normalized_jad(), kjx.installable_jar())):
        fd, tmp = tempfile.mkstemp(prefix=".kjx-", dir=str(out_dir))
        try:
            with os.fdopen(fd, "wb") as stream:
                stream.write(payload)
            os.replace(tmp, target)
        finally:
            if os.path.exists(tmp):
                os.unlink(tmp)
    return targets


def main(argv: Optional[List[str]] = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    sub = parser.add_subparsers(dest="command", required=True)
    info = sub.add_parser("info", help="print header, attributes and diagnostics as JSON")
    info.add_argument("file", type=Path)
    ext = sub.add_parser("extract", help="write the JAD (UTF-8) and normalized JAR")
    ext.add_argument("file", type=Path)
    ext.add_argument("output_dir", type=Path)
    args = parser.parse_args(argv)
    try:
        kjx = read(args.file)
        if args.command == "info":
            # ASCII escapes keep JSON lossless on redirected Windows code pages.
            print(json.dumps(kjx.summary(), indent=2))
        else:
            for path in extract(kjx, args.output_dir):
                print(path)
            for warning in kjx.warnings:
                print(f"kjx: warning: {warning}", file=sys.stderr)
        return 0
    except KjxError as exc:
        label = "unsupported format" if exc.kind == "unsupported" else "damaged container"
        print(f"kjx: {label}: {exc}", file=sys.stderr)
        return 3 if exc.kind == "unsupported" else 4
    except OSError as exc:
        print(f"kjx: {exc}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
