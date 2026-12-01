import struct
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
MERGE = ROOT / "scripts" / "merge-uf2.py"
MAGIC0, MAGIC1, MAGIC_END = 0x0A324655, 0x9E5D5157, 0x0AB16F30


def uf2_block(flags, address, number, total, family, payload, extension=b""):
    block = bytearray(512)
    struct.pack_into(
        "<IIIIIIII", block, 0, MAGIC0, MAGIC1, flags, address,
        len(payload), number, total, family
    )
    block[32:32 + len(payload)] = payload
    block[32 + 256:32 + 256 + len(extension)] = extension
    struct.pack_into("<I", block, 508, MAGIC_END)
    return bytes(block)


class MergeUf2Tests(unittest.TestCase):
    def test_preserves_program_extension_and_metadata(self):
        extension = struct.pack("<II", 0x9957E304, 0x00000000)
        first = uf2_block(0xA000, 0x10000000, 0, 2, 0xE48BFF57,
                          bytes(range(256)), extension)
        second = uf2_block(0x2000, 0x10000100, 1, 2, 0xE48BFF59,
                           bytes(reversed(range(256))))
        with tempfile.TemporaryDirectory() as directory:
            directory = Path(directory)
            program = directory / "program.uf2"
            filesystem = directory / "fs.img"
            output = directory / "combined.uf2"
            program.write_bytes(first + second)
            filesystem.write_bytes(bytes([0xA5]) * 256)
            subprocess.run(
                [sys.executable, str(MERGE), str(program), str(filesystem),
                 "0x10180000", str(output)], check=True, capture_output=True,
                 text=True
            )
            merged = output.read_bytes()
            self.assertEqual(len(merged), 3 * 512)
            self.assertEqual(merged[:20], first[:20])
            self.assertEqual(merged[28:512], first[28:512])
            self.assertEqual(merged[512:532], second[:20])
            self.assertEqual(merged[540:1024], second[28:512])
            self.assertEqual(struct.unpack_from("<II", merged, 20), (0, 3))
            self.assertEqual(struct.unpack_from("<II", merged, 512 + 20), (1, 3))
            self.assertEqual(struct.unpack_from("<I", merged, 512 * 2 + 12)[0], 0x10180000)

    def test_rejects_truncated_block(self):
        with tempfile.TemporaryDirectory() as directory:
            directory = Path(directory)
            program = directory / "program.uf2"
            program.write_bytes(b"short")
            with self.assertRaises(subprocess.CalledProcessError):
                subprocess.run(
                    [sys.executable, str(MERGE), str(program), str(program),
                     "0x10180000", str(directory / "out.uf2")],
                    check=True, capture_output=True, text=True
                )


if __name__ == "__main__":
    unittest.main()
