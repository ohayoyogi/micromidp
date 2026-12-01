import subprocess
import tempfile
import unittest
import sys
from pathlib import Path


ROOT = Path(__file__).parents[1]
CHECK = ROOT / "scripts/lib/check-font-pack.py"


def listing(profile):
    sizes = {
        "vkvm_japanese_font": 24,
        "vkvm_jp_codepoints": 6879 * 2,
        "vkvm_jp_12_full_bits": 6879 * 12 * 2,
        "vkvm_jp_16_full_bits": 6879 * 16 * 2,
    }
    if profile == "standard":
        sizes["vkvm_jp_14_full_bits"] = 6879 * 14 * 2
    return "\n".join(f"00000000 {size:08x} R {name}" for name, size in sizes.items()) + "\n"


class FontPackTests(unittest.TestCase):
    def run_check(self, text, profile):
        with tempfile.TemporaryDirectory() as directory:
            listing_path = Path(directory) / "nm.txt"
            listing_path.write_text(text, encoding="ascii")
            return subprocess.run(
                [sys.executable, str(CHECK), str(listing_path), profile],
                capture_output=True, text=True, check=False,
            )

    def assert_check_ok(self, result):
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_standard_and_roomy_layouts(self):
        self.assert_check_ok(self.run_check(listing("standard"), "standard"))
        self.assert_check_ok(self.run_check(listing("roomy"), "roomy"))

    def test_rejects_wrong_glyph_size_and_standard_missing_14(self):
        wrong = listing("roomy").replace("00035be0", "00000001")
        self.assertNotEqual(self.run_check(wrong, "roomy").returncode, 0)
        self.assertNotEqual(self.run_check(listing("roomy"), "standard").returncode, 0)


if __name__ == "__main__":
    unittest.main()
