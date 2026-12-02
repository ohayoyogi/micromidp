"""KJX container tests. Fixtures are built here from the layout in tools/kjx.py; no real KJX
is used, so these show the parser follows that layout, not that any distributed KJX parses."""
import importlib.util
import json
import os
import struct
import subprocess
import sys
import tempfile
import unittest
import zipfile
from io import BytesIO
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("kjx", ROOT / "tools/kjx.py")
kjx = importlib.util.module_from_spec(spec)
sys.modules["kjx"] = kjx
spec.loader.exec_module(kjx)

JAD_TEXT = "MIDlet-Name: テスト\r\nMIDlet-1: テスト, , Game\r\nMicroEdition-Profile: MIDP-2.0\r\nMIDlet-X-Note: 全角\r\n"


def make_jar(entries=None, comment=b""):
    buf = BytesIO()
    with zipfile.ZipFile(buf, "w", zipfile.ZIP_DEFLATED) as z:
        for name, data in (entries or {"META-INF/MANIFEST.MF": b"Manifest-Version: 1.0\r\n",
                                       "Game.class": b"\xca\xfe\xba\xbe" * 20}).items():
            z.writestr(name, data)
        z.comment = comment
    return buf.getvalue()


def make_kjx(jad_text=JAD_TEXT, jar=None, name="Game.kjx", jad_name="Game.jad", start=0,
             jad_bytes=None, trailer=b""):
    jar = make_jar() if jar is None else jar
    jad = jad_text.encode("cp932") if jad_bytes is None else jad_bytes
    n, jn = name.encode("cp932"), jad_name.encode("cp932")
    return (b"KJX" + bytes([start, len(n)]) + n + struct.pack(">HB", len(jad), len(jn)) + jn +
            jad + jar + trailer)


def with_size(jar, extra=0):
    return JAD_TEXT + f"MIDlet-Jar-Size: {len(jar) + extra}\r\n"


class Parse(unittest.TestCase):
    def test_valid_container(self):
        jar = make_jar()
        result = kjx.parse(make_kjx(with_size(jar), jar))
        self.assertEqual(result.jad_name, "Game.jad")
        self.assertEqual(result.kjx_name, "Game.kjx")
        self.assertEqual(result.attribute("MIDlet-Name"), "テスト")
        self.assertEqual(result.attribute("MIDlet-X-Note"), "全角")
        self.assertEqual(result.jar, jar)
        self.assertEqual(result.trailer, b"")
        self.assertEqual(result.warnings, [])

    def test_trailer_of_any_length_is_dropped(self):
        jar = make_jar()
        for length in (1, 330, 331, 4096):
            trailer = bytes(range(256)) * 17
            result = kjx.parse(make_kjx(with_size(jar), jar, trailer=trailer[:length]))
            self.assertEqual(result.jar, jar, length)
            self.assertEqual(len(result.trailer), length)
            self.assertTrue(any("follow the ZIP end record" in w for w in result.warnings))

    def test_trailer_containing_a_fake_end_record(self):
        jar = make_jar()
        fake = kjx.ZIP_EOCD + b"\xff" * 18
        result = kjx.parse(make_kjx(with_size(jar), jar, trailer=fake))
        self.assertEqual(result.jar, jar)

    def test_zip_comment_is_part_of_the_jar(self):
        jar = make_jar(comment=b"comment")
        result = kjx.parse(make_kjx(with_size(jar), jar, trailer=b"\0" * 10))
        self.assertEqual(result.jar, jar)

    def test_size_mismatch_is_reported_and_rewritten(self):
        jar = make_jar()
        result = kjx.parse(make_kjx(with_size(jar, 330), jar, trailer=b"\0" * 330))
        self.assertTrue(any("MIDlet-Jar-Size" in w for w in result.warnings))
        self.assertIn(f"MIDlet-Jar-Size: {len(result.installable_jar())}\r\n".encode(),
                      result.normalized_jad())

    def test_missing_size_is_added(self):
        result = kjx.parse(make_kjx(JAD_TEXT))
        self.assertTrue(any("no MIDlet-Jar-Size" in w for w in result.warnings))
        self.assertIn(b"MIDlet-Jar-Size:", result.normalized_jad())

    def test_jar_url_points_to_extracted_sibling(self):
        jad = with_size(make_jar()) + "MIDlet-Jar-URL: Download.jar\r\n"
        result = kjx.parse(make_kjx(jad, jad_name="Different.jad"))
        with tempfile.TemporaryDirectory() as directory:
            jad_path, jar_path = kjx.extract(result, Path(directory))
            attrs = dict(kjx.parse_attributes(jad_path.read_text(encoding="utf-8")))
            self.assertEqual(attrs["MIDlet-Jar-URL"], jar_path.name)

    def test_missing_jar_url_is_added(self):
        attrs = kjx.parse_attributes(JAD_TEXT)
        no_url = "".join(f"{key}: {value}\r\n" for key, value in attrs if key != "MIDlet-Jar-URL")
        result = kjx.parse(make_kjx(no_url))
        self.assertIn(b"MIDlet-Jar-URL: Game.jar\r\n", result.normalized_jad())

    def test_normalized_jad_is_utf8_and_keeps_attributes(self):
        jad = with_size(make_jar()) + "MIDlet-Jar-URL: Game.jar\r\n"
        result = kjx.parse(make_kjx(jad))
        text = result.normalized_jad().decode("utf-8")
        self.assertIn("MIDlet-X-Note: 全角", text)
        self.assertEqual([k for k, _ in kjx.parse_attributes(text)],
                         [k for k, _ in result.attributes])

    def test_start_jad_pos_is_recorded(self):
        self.assertEqual(kjx.parse(make_kjx(with_size(make_jar()), start=7)).start_jad_pos, 7)


def manifest_attrs(jar):
    with zipfile.ZipFile(BytesIO(jar)) as z:
        return kjx._manifest_main_section(z.read("META-INF/MANIFEST.MF").decode("utf-8"))[0]


class Merge(unittest.TestCase):
    MANIFEST = (b"Manifest-Version: 1.0\r\nMIDlet-Name: FromManifest\r\nMIDlet-X-Only: m\r\n"
                b"\r\nName: Game.class\r\nSealed: true\r\n")

    def jar(self):
        return make_jar({"META-INF/MANIFEST.MF": self.MANIFEST, "Game.class": b"\xca\xfe\xba\xbe",
                         "res/a.png": b"png"})

    def merge(self, jad):
        return kjx.merge_jad_into_jar(self.jar(), kjx.parse_attributes(jad))

    def test_jad_wins_and_adds_attributes(self):
        attrs = dict(manifest_attrs(self.merge("MIDlet-Name: FromJad\r\nMIDlet-X-New: n\r\n")))
        self.assertEqual(attrs["MIDlet-Name"], "FromJad")
        self.assertEqual(attrs["MIDlet-X-New"], "n")
        self.assertEqual(attrs["MIDlet-X-Only"], "m")
        self.assertEqual(attrs["Manifest-Version"], "1.0")

    def test_jar_describing_attributes_are_not_copied(self):
        attrs = dict(manifest_attrs(self.merge("MIDlet-Jar-URL: http://x/a.jar\r\nMIDlet-Jar-Size: 9\r\n")))
        self.assertNotIn("MIDlet-Jar-URL", attrs)
        self.assertNotIn("MIDlet-Jar-Size", attrs)

    def test_other_entries_and_sections_survive(self):
        merged = self.merge("MIDlet-X-New: n\r\n")
        with zipfile.ZipFile(BytesIO(merged)) as z:
            self.assertIsNone(z.testzip())
            self.assertEqual(z.read("Game.class"), b"\xca\xfe\xba\xbe")
            self.assertEqual(z.read("res/a.png"), b"png")
            self.assertEqual(z.namelist()[0], "META-INF/MANIFEST.MF")
            self.assertIn(b"\r\n\r\nName: Game.class\r\nSealed: true\r\n", z.read("META-INF/MANIFEST.MF"))

    def test_long_japanese_value_is_wrapped_and_round_trips(self):
        value = "全角" * 60 + "abc" * 40
        merged = self.merge(f"MIDlet-X-Long: {value}\r\n")
        with zipfile.ZipFile(BytesIO(merged)) as z:
            raw = z.read("META-INF/MANIFEST.MF")
        self.assertTrue(all(len(line) <= 72 for line in raw.split(b"\r\n")))
        self.assertEqual(dict(manifest_attrs(merged))["MIDlet-X-Long"], value)

    def test_jar_without_a_manifest_gets_one(self):
        merged = kjx.merge_jad_into_jar(make_jar({"Game.class": b"x"}), [("MIDlet-X-A", "1")])
        self.assertEqual(dict(manifest_attrs(merged))["MIDlet-X-A"], "1")

    def test_normalized_jad_size_matches_the_installable_jar(self):
        result = kjx.parse(make_kjx(with_size(make_jar())))
        size = len(result.installable_jar())
        self.assertIn(f"MIDlet-Jar-Size: {size}\r\n".encode(), result.normalized_jad())


class Rejects(unittest.TestCase):
    def check(self, data, kind, code):
        with self.assertRaises(kjx.KjxError) as ctx:
            kjx.parse(data)
        self.assertEqual((ctx.exception.kind, ctx.exception.code), (kind, code))

    def test_plain_jar_and_foreign_files_are_unsupported_not_corrupt(self):
        self.check(make_jar(), "unsupported", "PLAIN_JAR")
        self.check(b"\x7fELF" + b"\0" * 64, "unsupported", "NOT_KJX")
        self.check(b"", "unsupported", "NOT_KJX")

    def test_every_truncation_is_reported_without_crashing(self):
        data = make_kjx(with_size(make_jar()))
        for cut in range(len(data)):
            with self.assertRaises(kjx.KjxError, msg=str(cut)):
                kjx.parse(data[:cut])

    def test_truncated_header_and_missing_jar(self):
        data = make_kjx(with_size(make_jar()))
        self.check(data[:2], "unsupported", "NOT_KJX")
        self.check(data[:4], "corrupt", "TRUNCATED")
        jad_end = len(make_kjx(with_size(make_jar()), jar=b""))
        self.check(data[:jad_end], "corrupt", "TRUNCATED")

    def test_jad_length_larger_than_file(self):
        data = bytearray(make_kjx(with_size(make_jar())))
        offset = 3 + 1 + 1 + len("Game.kjx")
        data[offset:offset + 2] = b"\xff\xff"
        self.check(bytes(data), "corrupt", "TRUNCATED")

    def test_bad_names(self):
        for bad in ("../Game.jad", "a/b.jad", "a\\b.jad", "C:x.jad", "..", ""):
            self.check(make_kjx(jad_name=bad), "corrupt", "BAD_NAME")
        self.check(make_kjx(jad_name="Game.txt"), "corrupt", "BAD_NAME")
        self.check(make_kjx(name="../x.kjx"), "corrupt", "BAD_NAME")

    def test_jad_encoding(self):
        self.check(make_kjx(jad_bytes=b"MIDlet-Name: \x81\r\n"), "corrupt", "JAD_ENCODING")

    def test_bad_jad_line(self):
        self.check(make_kjx("MIDlet-Name\r\n"), "corrupt", "BAD_JAD")

    def test_jar_part_is_not_a_zip(self):
        self.check(make_kjx(jar=b"not a zip at all"), "unsupported", "NOT_A_JAR")

    def test_truncated_jar(self):
        jar = make_jar()
        self.check(make_kjx(jar=jar[:len(jar) // 2]), "corrupt", "BAD_JAR")
        self.check(make_kjx(jar=jar[:-1]), "corrupt", "BAD_JAR")

    def test_corrupt_entry(self):
        jar = bytearray(make_jar({"a.txt": b"hello" * 100}, ))
        jar[jar.index(b"a.txt") + 10] ^= 0xFF
        self.check(make_kjx(jar=bytes(jar)), "corrupt", "BAD_JAR")

    def test_path_escape_in_jar(self):
        for name in ("../evil", "/abs", "a/../../b"):
            self.check(make_kjx(jar=make_jar({name: b"x"})), "corrupt", "PATH_ESCAPE")

    def test_end_record_with_impossible_directory(self):
        jar = bytearray(make_jar())
        eocd = jar.rindex(kjx.ZIP_EOCD)
        struct.pack_into("<I", jar, eocd + 12, 0xFFFFFFF0)  # central directory size
        self.check(make_kjx(jar=bytes(jar)), "corrupt", "BAD_JAR")


class Extract(unittest.TestCase):
    def test_extract_and_refuse_overwrite(self):
        jar = make_jar()
        result = kjx.parse(make_kjx(with_size(jar, 5), jar, trailer=b"\0" * 5))
        with tempfile.TemporaryDirectory() as td:
            jad, out = kjx.extract(result, Path(td))
            self.assertEqual(out.read_bytes(), result.installable_jar())
            self.assertIn(f"MIDlet-Jar-Size: {len(out.read_bytes())}", jad.read_text(encoding="utf-8"))
            with self.assertRaises(FileExistsError):
                kjx.extract(result, Path(td))

    def test_command_line_exit_codes(self):
        tool = str(ROOT / "tools/kjx.py")
        with tempfile.TemporaryDirectory() as td:
            good, plain, bad = (Path(td) / n for n in ("g.kjx", "p.jar", "b.kjx"))
            good.write_bytes(make_kjx(with_size(make_jar())))
            plain.write_bytes(make_jar())
            bad.write_bytes(make_kjx(with_size(make_jar()))[:40])
            def run(*args, **options):
                return subprocess.run([sys.executable, tool, *args],
                                      capture_output=True, text=True, **options)

            info = run("info", str(good), encoding="cp1252",
                       env=dict(os.environ, PYTHONIOENCODING="cp1252"))
            self.assertEqual(info.returncode, 0, info.stderr)
            self.assertIn(["MIDlet-Name", "テスト"], json.loads(info.stdout)["attributes"])
            self.assertEqual(run("extract", str(good), str(Path(td) / "out")).returncode, 0)
            self.assertEqual(run("info", str(plain)).returncode, 3)
            self.assertEqual(run("info", str(bad)).returncode, 4)
            self.assertEqual(run("info", str(Path(td) / "missing")).returncode, 2)


if __name__ == "__main__":
    unittest.main()
