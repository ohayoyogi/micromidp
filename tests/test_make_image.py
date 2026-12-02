"""Host integration tests. SPIFFSGEN points at the matching official IDF script."""
import argparse
import contextlib
import importlib.util
import io
import json
import os
import struct
import subprocess
import sys
import tempfile
import unittest
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def load(name, path):
    spec = importlib.util.spec_from_file_location(name, path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


image = load("make_image", ROOT / "tools/make-image.py")
exporter = load("export_image", ROOT / "scripts/export-image-kit.py")


def write(path, data):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(data)


def uf2(address, payload=b"firmware", family=0xE48BFF59, flags=0x2000,
        extensions=b""):
    data = bytearray(payload.ljust(476, b"\x55"))
    if extensions:
        start = (len(payload) + 3) & ~3
        data[start:start + len(extensions)] = extensions
    return (struct.pack("<8I", image.MAGIC0, image.MAGIC1, flags, address,
                        len(payload), 0, 1, family) + bytes(data) +
            struct.pack("<I", image.MAGIC_END))


def jar(path, preverified=True):
    # Synthetic packing fixture, not a runnable MIDlet or runtime verification.
    with zipfile.ZipFile(path, "w") as archive:
        archive.writestr("META-INF/MANIFEST.MF", "Manifest-Version: 1.0\r\nMIDlet-Name: Test\r\n"
                         "MIDlet-Version: 1.0\r\nMIDlet-Vendor: Test\r\nMIDlet-1: Test,,pkg.\r\n Main\r\n"
                         "MicroEdition-Profile: MIDP-2.0\r\nMicroEdition-Configuration: CLDC-1.1\r\n\r\n")
        archive.writestr("pkg/Main.class", b"\xca\xfe\xba\xbe" + (b"StackMap" if preverified else b"plain"))


class ImageTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory(prefix="image test 日本語 ")
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.jar = self.root / "custom.jar"
        jar(self.jar)

    def export_rp(self, boot="midlet", program_flags=0x2000, kddip=False):
        source = self.root / "source"
        properties = (b"microedition.profiles = KDDIP-3.0 MIDP-2.0\n" if kddip else b"config")
        write(source / "vkvm/lib/jwc_properties.ini", properties)
        write(source / "vkvm/lib/empty", b"")
        write(source / "vkvm/appdb/_main.ks", b"seed")
        write(source / "vkvm/lib/manager.jad", b"logo-displayed: 1")
        write(source / "vkvm/_suites.dat", b"stale")
        write(source / "vkvm/old.jar", b"old game")
        program = self.root / "program.uf2"
        extension = bytes((8, 0x34, 0x12, 0x56)) + b"test" + b"\0\0\0\0"
        program.write_bytes(uf2(0x10000000, flags=program_flags,
                                extensions=extension if program_flags & 0x8000 else b"") +
                           uf2(0x10FFFF00, b"metadata", image.ABSOLUTE_FAMILY))
        kit = self.root / "image-kit"
        exporter.export(argparse.Namespace(target="rp2350", output=kit, board="test", boot_mode=boot,
                                          filesystem_root=source, firmware=program,
                                          flash_size=2097152, fs_offset=1376256, fs_size=65536))
        return kit, program

    def open_fs(self, data):
        fs = image.LittleFS(context=image.UserContext(buffer=bytearray(data)), mount=False,
                            block_size=4096, block_count=len(data) // 4096, read_size=256,
                            prog_size=256, cache_size=256, lookahead_size=32, block_cycles=500)
        fs.mount()
        self.addCleanup(fs.unmount)
        return fs

    def test_export_cli_uf2_preserves_firmware_and_clean_custom_fs(self):
        for boot in ("midlet", "ams"):
            with self.subTest(boot=boot):
                kit, program = self.export_rp(boot)
                output = self.root / (boot + ".uf2")
                subprocess.run([sys.executable, str(kit / "tools/make-image.py"), "--base", str(kit),
                                "--jar", str(self.jar), "--output", str(output)], check=True)
                blocks = image.uf2_blocks(output)
                for before, after in zip(image.uf2_blocks(program), blocks):
                    self.assertEqual(before[:20], after[:20])
                    self.assertEqual(before[28:], after[28:])
                data = b"".join(b[32:288] for b in blocks[2:])
                fs = self.open_fs(data)
                with fs.open("/vkvm/app.jar", "rb") as stream:
                    self.assertEqual(stream.read(), self.jar.read_bytes())
                self.assertNotIn("_suites.dat", fs.listdir("/vkvm"))
                self.assertNotIn("old.jar", fs.listdir("/vkvm"))
                if boot == "ams":
                    with fs.open("/vkvm/apps.txt") as stream:
                        self.assertEqual(stream.read(), "app.jar\n")
                # Next subtest exports to its own directory without touching prior outputs.
                self.root = self.root / "next"
                self.root.mkdir()
                self.jar = self.root / "custom.jar"
                jar(self.jar)

    def test_kjx_container_installs_its_jar_with_the_jad_attributes(self):
        # The container is synthetic (layout in tools/kjx.py); no real KJX is involved.
        kit, _ = self.export_rp()
        payload = self.jar.read_bytes()
        name = b"Custom.jad"
        jad = b"MIDlet-Name: Test\r\nMIDlet-X-Only-In-Jad: yes\r\nMIDlet-Jar-Size: %d\r\n" % len(payload)
        container = self.root / "custom.kjx"
        container.write_bytes(b"KJX\x00\x0aCustom.kjx" + struct.pack(">HB", len(jad), len(name)) +
                              name + jad + payload + b"\x00" * 330)
        output = self.root / "wrapped.uf2"
        stderr = io.StringIO()
        with contextlib.redirect_stderr(stderr):
            image.build(kit, container, output)
        self.assertIn("does not include KDDIP", stderr.getvalue())
        fs = self.open_fs(b"".join(b[32:288] for b in image.uf2_blocks(output)[2:]))
        with fs.open("/vkvm/app.jar", "rb") as stream:
            installed = stream.read()
        with zipfile.ZipFile(io.BytesIO(installed)) as archive:
            manifest = archive.read("META-INF/MANIFEST.MF").decode("utf-8")
            self.assertIn("MIDlet-X-Only-In-Jad: yes", manifest)
            self.assertNotIn("MIDlet-Jar-Size", manifest)
            self.assertEqual(archive.read("pkg/Main.class"),
                             zipfile.ZipFile(self.jar).read("pkg/Main.class"))
        damaged = self.root / "damaged.kjx"
        damaged.write_bytes(container.read_bytes()[:40])
        with self.assertRaises(ValueError):
            image.build(kit, damaged, self.root / "never.uf2")
        self.assertFalse((self.root / "never.uf2").exists())

    def test_kddip_kit_keeps_the_original_container_for_installation_on_device(self):
        kit, _ = self.export_rp(boot="ams", kddip=True)
        payload = self.jar.read_bytes()
        name = b"Custom.jad"
        jad = b"MicroEdition-Profile: KDDIP-3.0\r\nMIDlet-Jar-Size: %d\r\n" % len(payload)
        container = self.root / "custom.KJX"
        raw = (b"KJX\x00\x0aCustom.kjx" + struct.pack(">HB", len(jad), len(name)) +
               name + jad + payload + b"trailer")
        container.write_bytes(raw)
        output = self.root / "kddip.uf2"
        image.build(kit, container, output)
        fs = self.open_fs(b"".join(b[32:288] for b in image.uf2_blocks(output)[2:]))
        with fs.open("/vkvm/app.kjx", "rb") as stream:
            self.assertEqual(stream.read(), raw)
        with fs.open("/vkvm/apps.txt") as stream:
            self.assertEqual(stream.read(), "app.kjx\n")
        self.assertNotIn("app.jar", fs.listdir("/vkvm"))

    def test_uf2_extension_tags_are_accepted_and_preserved(self):
        # UF2 spec extension tags: size/type header, payload, then a zero
        # size/type terminator.  picotool-generated RP images may set 0x8000.
        tag = bytes((8, 0x34, 0x12, 0x56)) + b"test" + b"\0\0\0\0"
        program = self.root / "extended.uf2"
        program.write_bytes(uf2(0x10000000, b"firmware", flags=0xA000,
                                extensions=tag))
        blocks = image.uf2_blocks(program)
        self.assertEqual(struct.unpack_from("<I", blocks[0], 8)[0], 0xA000)
        self.assertEqual(blocks[0][32 + 8:32 + 8 + len(tag)], tag)

    def test_export_preserves_extension_flag_and_data(self):
        kit, program = self.export_rp(program_flags=0xA000)
        output = self.root / "extended-output.uf2"
        image.build(kit, self.jar, output)
        before, after = image.uf2_blocks(program)[0], image.uf2_blocks(output)[0]
        self.assertEqual(before[:20], after[:20])
        self.assertEqual(before[32:], after[32:])

    def test_uf2_extension_tags_must_fit_and_terminate(self):
        # A declared tag extending into the reserved block padding is invalid.
        malformed = self.root / "malformed.uf2"
        malformed.write_bytes(uf2(0x10000000, b"firmware", flags=0xA000,
                                  extensions=bytes((0xFF, 1, 2, 3))))
        with self.assertRaisesRegex(image.ImageError, "extension tag"):
            image.uf2_blocks(malformed)

    def test_invalid_input_never_creates_output(self):
        kit, _ = self.export_rp()
        output = self.root / "bad.uf2"
        original = (kit / "image.json").read_text()
        for change in (lambda m: m["storage"].update(offset=-4096),
                       lambda m: m["storage"].update(offset=0),
                       lambda m: m.update(schema=99)):
            meta = json.loads(original)
            change(meta)
            (kit / "image.json").write_text(json.dumps(meta))
            with self.assertRaises(image.ImageError):
                image.build(kit, self.jar, output)
            self.assertFalse(output.exists())
        (kit / "image.json").write_text(original)
        (kit / "firmware.uf2").write_bytes(b"corrupt")
        with self.assertRaisesRegex(image.ImageError, "checksum"):
            image.build(kit, self.jar, output)
        self.assertFalse(output.exists())

    def test_missing_source_capacity_and_overwrite(self):
        output = self.root / "fs.bin"
        with self.assertRaises(image.ImageError):
            image.make_littlefs(self.root / "missing", output, 65536)
        source = self.root / "source"
        write(source / "large", bytes(range(256)) * 1000)
        output.write_bytes(b"existing")
        with self.assertRaises(image.ImageError):
            image.make_littlefs(source, output, 16384)
        self.assertEqual(output.read_bytes(), b"existing")
        jar(self.jar, False)
        with self.assertRaisesRegex(image.ImageError, "StackMap"):
            image.jar_identity(self.jar)

    def test_missing_metadata_and_path_escape(self):
        with self.assertRaisesRegex(image.ImageError, "image.json"):
            image.metadata(self.root)
        for path in ("../outside", "C:\\outside", "/outside", "a\\..\\outside"):
            with self.assertRaises(image.ImageError):
                image.inside(self.root, path)

    @unittest.skipUnless(os.environ.get("SPIFFSGEN"), "set SPIFFSGEN to the official IDF v5.3 generator")
    def test_esp_export_cli_matches_official_generator_and_preserves_regions(self):
        build = self.root / "build"
        regions = [(0, "bootloader/bootloader.bin", b"boot"),
                   (0x8000, "partition_table/partition-table.bin", b"part"),
                   (0x10000, "micromidp_esp32s3.bin", b"app")]
        for _, name, data in regions:
            write(build / name, data)
        write(build / "storage.bin", b"\xff" * 65536)
        (build / "flash_args").write_text("--flash_mode dio --flash_freq 80m --flash_size 4MB\n" +
            "\n".join(f"{offset:#x} {name}" for offset, name, _ in regions) + "\n0x30000 storage.bin\n")
        source = self.root / "storage"
        write(source / "lib/jwc_properties.ini", b"config")
        write(source / "lib/manager.jad", b"logo-displayed: 1")
        write(source / "appdb/_main.ks", b"seed")
        write(source / "_suites.dat", b"discard")
        sdk = self.root / "sdkconfig"
        sdk.write_text("CONFIG_SPIFFS_PAGE_SIZE=256\nCONFIG_SPIFFS_OBJ_NAME_LEN=32\nCONFIG_SPIFFS_META_LENGTH=4\n"
                       "CONFIG_SPIFFS_USE_MAGIC=y\n# CONFIG_SPIFFS_USE_MAGIC_LENGTH is not set\n")
        license_file = self.root / "LICENSE"
        license_file.write_text("test fixture")
        kit = self.root / "kit"
        exporter.export(argparse.Namespace(target="esp32s3", output=kit, board="esp-test", boot_mode="ams",
            filesystem_root=source, build=build, sdkconfig=sdk, spiffsgen=Path(os.environ["SPIFFSGEN"]),
            idf_license=license_file, idf_version="v5.3"))
        output = self.root / "custom.bin"
        subprocess.run([sys.executable, str(kit / "tools/make-image.py"), "--base", str(kit),
                        "--jar", str(self.jar), "--output", str(output)], check=True)
        data = output.read_bytes()
        for offset, _, expected in regions:
            self.assertEqual(data[offset:offset + len(expected)], expected)
        import shutil
        expected_root = self.root / "expected-root"
        shutil.copytree(kit / "filesystem", expected_root)
        (expected_root / "app.jar").write_bytes(self.jar.read_bytes())
        (expected_root / "apps.txt").write_text("app.jar\n", encoding="utf-8")
        expected = self.root / "expected.bin"
        subprocess.run([sys.executable, os.environ["SPIFFSGEN"], "65536", str(expected_root), str(expected),
                        "--page-size", "256", "--obj-name-len", "32", "--meta-len", "4",
                        "--use-magic", "--no-magic-len"], check=True)
        self.assertEqual(data[0x30000:], expected.read_bytes())
        self.assertFalse((kit / "filesystem/_suites.dat").exists())


if __name__ == "__main__":
    unittest.main()
