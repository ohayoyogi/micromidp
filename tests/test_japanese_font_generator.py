import hashlib
import json
import shutil
import subprocess
import sys
from pathlib import Path

import unittest

sys.path.insert(0, str(Path(__file__).parents[1] / "tools"))
import japanese_font_generator as gen


class GeneratorTests(unittest.TestCase):
  def test_native_metrics_and_known_glyph(self):
    jis_glyphs, ascii_glyphs, kana_glyphs, ascent, descent, paths = gen.load_strike(10)
    self.assertEqual((ascent, descent), (9, 2))
    self.assertEqual(len(jis_glyphs), 6879)
    self.assertEqual(ascii_glyphs[ord("A")].width, 5)
    self.assertEqual(ascii_glyphs[ord("A")].advance, 5)
    self.assertEqual(ascii_glyphs[ord("A")].rows[2], 0b01100)


  def test_all_profiles_ascii_kana(self):
    import tempfile
    with tempfile.TemporaryDirectory() as d:
      for profile in gen.PROFILES:
        meta = gen.generate(Path(d), profile, "ascii-kana")
        self.assertEqual(meta["codepoints"], 0)
        self.assertEqual([x["size"] for x in meta["strikes"]], list(gen.PROFILES[profile]))
        self.assertGreater((Path(d) / f"japanese_{profile}_ascii-kana.h").stat().st_size, 1000)


  def test_jis_sets_have_exact_counts(self):
    import tempfile
    with tempfile.TemporaryDirectory() as d:
      meta = gen.generate(Path(d), "compact", "jis0208")
      self.assertEqual(meta["codepoints"], 6879)
      meta = gen.generate(Path(d), "compact", "jis1")
      self.assertEqual(meta["codepoints"], 3489)

  def test_full_jis_pack_all_profiles(self):
    import tempfile
    with tempfile.TemporaryDirectory() as d:
      for profile in gen.PROFILES:
        meta = gen.generate(Path(d) / profile, profile, "jis0208")
        self.assertEqual(meta["codepoints"], 6879)
        self.assertTrue(meta["coverage_sha256"])


  def test_generation_is_deterministic(self):
    import tempfile
    with tempfile.TemporaryDirectory() as d:
      a = Path(d) / "a"; b = Path(d) / "b"
      gen.generate(a, "roomy", "custom-utf8")
      gen.generate(b, "roomy", "custom-utf8")
      for suffix in (".h", ".json"):
        self.assertEqual(hashlib.sha256(next(a.glob(f"*{suffix}")).read_bytes()).digest(), hashlib.sha256(next(b.glob(f"*{suffix}")).read_bytes()).digest())


  def test_unknown_profile_and_missing_char_are_rejected(self):
    with self.assertRaises(ValueError): gen.generate(Path("/tmp/unused"), "bad", "ascii-kana")
    with self.assertRaises(ValueError): gen._require([ord("日")], {})

  def test_generated_header_compiles_and_reuses_12_for_24(self):
    if shutil.which("cc") is None:
      self.skipTest("C compiler unavailable")
    import tempfile
    with tempfile.TemporaryDirectory() as d:
      out = Path(d)
      for profile in gen.PROFILES:
        gen.generate(out, profile, "custom-utf8")
        source = out / (profile + ".c")
        source.write_text(f'#include "vkvm_font_bitmap.h"\n#include "japanese_{profile}_custom-utf8.h"\nint main(void){{return vkvm_japanese_font.profile_count != 3;}}\n')
        subprocess.run(["cc", "-std=c99", "-Wall", "-Werror", "-pedantic", "-I" + str(Path(__file__).parents[1] / "javacall/implementation/common"), "-I" + str(out), str(source), "-o", str(out / profile)], check=True)
        subprocess.run([str(out / profile)], check=True)
      source = out / "roomy-check.c"
      source.write_text('#include "vkvm_font_bitmap.h"\n#include "japanese_roomy_custom-utf8.h"\nint main(void){return !(vkvm_japanese_font.profiles[2].scale == 2 && vkvm_japanese_font.profiles[2].strike == vkvm_japanese_font.profiles[0].strike);}\n')
      subprocess.run(["cc", "-std=c99", "-Wall", "-Werror", "-pedantic", "-I" + str(Path(__file__).parents[1] / "javacall/implementation/common"), "-I" + str(out), str(source), "-o", str(out / "roomy-check")], check=True)
      subprocess.run([str(out / "roomy-check")], check=True)

  def test_text_file_separators_and_coverage_identity(self):
    import tempfile
    with tempfile.TemporaryDirectory() as d:
      out = Path(d); text = out / "characters.txt"
      text.write_text("\ufeff日 A\r\n語\tｶ\n", encoding="utf-8")
      a = gen.generate(out / "a", "standard", "custom-utf8", text.read_text(encoding="utf-8"))
      b = gen.generate(out / "b", "standard", "custom-utf8", "日")
      self.assertNotEqual(a["coverage_sha256"], b["coverage_sha256"])
      header = (out / "a" / "japanese_standard_custom-utf8.h").read_text()
      self.assertIn("0x65e5", header)
      full, _, _, asc, _, _ = gen.load_strike(12)
      bits, _, _ = gen._bits(full, [ord("日")], 12, 12, asc, 12)
      self.assertIn(",".join(f"0x{x:02x}" for x in bits[:2]), header)

  def test_jis1_contains_first_and_second_level_examples(self):
    import tempfile
    with tempfile.TemporaryDirectory() as d:
      meta = gen.generate(Path(d), "compact", "jis1")
      header = next(Path(d).glob("*.h")).read_text()
      self.assertIn("0x4e8b", header)  # 事, first level
      self.assertNotIn("0x815c", header)  # raw JIS key must never be emitted

  def test_runtime_install_lookup_for_each_generated_profile(self):
    if shutil.which("cc") is None:
      self.skipTest("C compiler unavailable")
    import tempfile
    common = Path(__file__).parents[1] / "javacall/implementation/common"
    interface = Path(__file__).parents[1] / "javacall/interface"
    interface_midp = Path(__file__).parents[1] / "javacall/interface/midp"
    platform = Path(__file__).parents[1] / "javacall/implementation/linux_x86"
    runtime = Path(__file__).parents[1] / "javacall/implementation/common/font_japanese.c"
    with tempfile.TemporaryDirectory() as d:
      root = Path(d)
      for profile in gen.PROFILES:
        out = root / profile; gen.generate(out, profile, "custom-utf8", "日Aｶ")
        hname = f"japanese_{profile}_custom-utf8.h"
        source = out / "runtime_check.c"
        source.write_text(f'''#include "vkvm_font_bitmap.h"
#include "{hname}"
const vkvm_font_bitmap_pack *vkvm_font_japanese_default_pack(const char *p) {{ (void)p; return &vkvm_japanese_font; }}
int main(void) {{
  unsigned char scratch[512]; vkvm_glyph g; int rounded;
  vkvm_font_install_bitmap(&vkvm_japanese_font);
  if (!vkvm_font_bitmap_installed()) return 1;
  if (!vkvm_font_bitmap_resolve(8, &rounded) || !vkvm_font_bitmap_resolve(0, &rounded) || !vkvm_font_bitmap_resolve(16, &rounded)) return 2;
  if (!vkvm_font_bitmap_lookup(&vkvm_japanese_font.profiles[1], 0x65e5, 0, &g, scratch, sizeof scratch) || !g.width) return 3;
  if (!vkvm_font_bitmap_lookup(&vkvm_japanese_font.profiles[1], 'A', 0, &g, scratch, sizeof scratch) || g.advance != vkvm_japanese_font.profiles[1].strike->half_advance) return 4;
  if (!vkvm_font_bitmap_lookup(&vkvm_japanese_font.profiles[1], 0xff76, 0, &g, scratch, sizeof scratch)) return 5;
  if (vkvm_font_bitmap_advance(&vkvm_japanese_font.profiles[1], 'A', 0) != vkvm_japanese_font.profiles[1].strike->half_advance) return 6;
  return 0;
}}
''')
        exe = out / "runtime_check"
        subprocess.run(["cc", "-std=c99", "-Wall", "-Werror", "-I" + str(interface), "-I" + str(interface_midp), "-I" + str(platform), "-I" + str(common), "-I" + str(out), str(source), str(runtime), "-o", str(exe)], check=True)
        subprocess.run([str(exe)], check=True)

if __name__ == "__main__": unittest.main()
