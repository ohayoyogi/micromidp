"""The voice data of the micro-smaf-synth backend can be swapped (targets/common/synth_mss.c).

Builds a small host program from the glue and the engine, renders a clip through it and compares
the sample hashes: the built-in profile, a profile file that is the same data, a file that does not
exist, a file that is not a profile, and a file whose data differs. Needs a micro-smaf-synth checkout
(MSS_DIR, or third_party/micro-smaf-synth), gcc and numpy; skipped without them.

    python3 -m unittest tests.test_mss_profile    (from the repository root)
"""
import glob
import importlib.util
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
MSS_DIR = os.environ.get("MSS_DIR", os.path.join(ROOT, "third_party", "micro-smaf-synth"))


@unittest.skipUnless(os.path.exists(os.path.join(MSS_DIR, "mss.mk")) and shutil.which("gcc") and
                     importlib.util.find_spec("numpy") is not None,
                     "needs a micro-smaf-synth checkout (MSS_DIR), gcc and numpy (its profile generator)")
class MssProfileTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.mkdtemp(prefix="mss-profile-")
        cls.exe = os.path.join(cls.tmp, "probe")
        sources = sorted(glob.glob(os.path.join(MSS_DIR, "src", "*.c")))
        subprocess.check_call(
            ["gcc", "-O1", "-std=gnu11", "-DVKVM_MSS_PROFILE_FILE=1",
             "-I" + os.path.join(MSS_DIR, "include"),
             "-I" + os.path.join(ROOT, "javacall", "implementation", "jsr135_mmapi"),
             os.path.join(ROOT, "tests", "mss_profile_probe.c"),
             os.path.join(ROOT, "targets", "common", "synth_mss.c")] + sources + ["-lm", "-o", cls.exe])
        # the engine's own tables, voice bank and drums as a profile block: the bank is read back from
        # the C array that the engine is built with
        with open(os.path.join(MSS_DIR, "src", "gm_bank.c")) as c_source:
            bank = bytes(int(x) for x in re.findall(r"\b\d+\b", c_source.read().split("= {", 1)[1].split("};")[0]))
        bank_file = os.path.join(cls.tmp, "bank.msvb")
        with open(bank_file, "wb") as out:
            out.write(bank)
        cls.same = os.path.join(cls.tmp, "same.mspf")
        subprocess.check_call([sys.executable, os.path.join(MSS_DIR, "tools", "gen_default_profile.py"),
                               "--blob", cls.same, bank_file], cwd=MSS_DIR, stdout=subprocess.DEVNULL)
        with open(cls.same, "rb") as src:
            blob = bytearray(src.read())
        struct.pack_into("<I", blob, 33964, 70000)   # pitch_q16: about a quarter tone sharp
        cls.sharp = os.path.join(cls.tmp, "sharp.mspf")
        with open(cls.sharp, "wb") as out:
            out.write(bytes(blob))
        cls.garbage = os.path.join(cls.tmp, "garbage.bin")
        with open(cls.garbage, "wb") as out:
            out.write(bytes(range(256)) * 200)

    @classmethod
    def tearDownClass(cls):
        shutil.rmtree(cls.tmp, ignore_errors=True)

    def render(self, profile=None):
        env = dict(os.environ)
        env.pop("VKVM_MSS_PROFILE", None)
        if profile is not None:
            env["VKVM_MSS_PROFILE"] = profile
        run = subprocess.run([self.exe], env=env, capture_output=True, text=True)
        self.assertEqual(run.returncode, 0, run.stderr)
        return run.stdout.strip(), run.stderr

    def test_the_built_in_profile_is_deterministic(self):
        self.assertEqual(self.render()[0], self.render()[0])

    def test_a_profile_file_with_the_same_data_renders_the_same(self):
        built_in, _ = self.render()
        swapped, err = self.render(self.same)
        self.assertEqual(swapped, built_in)
        self.assertEqual(err, "")

    def test_a_profile_file_with_other_data_changes_the_sound(self):
        self.assertNotEqual(self.render(self.sharp)[0], self.render()[0])

    def test_a_missing_file_keeps_the_built_in_profile(self):
        built_in, _ = self.render()
        out, err = self.render(os.path.join(self.tmp, "no-such-file.mspf"))
        self.assertEqual(out, built_in)
        self.assertIn("cannot open the profile", err)

    def test_a_file_that_is_not_a_profile_keeps_the_built_in_profile(self):
        built_in, _ = self.render()
        out, err = self.render(self.garbage)
        self.assertEqual(out, built_in)
        self.assertIn("not a valid MSPF block", err)


if __name__ == "__main__":
    unittest.main()
