import contextlib
import io
import importlib.util
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import textwrap
import time
import unittest
from unittest import mock


ROOT = Path(__file__).parents[1]
SPEC = importlib.util.spec_from_file_location("libretro_smoke", ROOT / "scripts/run-libretro-smoke.py")
SMOKE = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(SMOKE)


class LibretroSmokeGuardsTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name)
        self.jar = self.root / "size.jar"
        self.jar.write_bytes(b"size-fixture")
        self.screenshot = self.root / "final.png"
        self.screenshot.write_bytes(b"png")
        self.suites = self.root / "_suites.dat"
        self.suites.write_bytes(b"suite")
        self.stored = self.root / "00000002.jar"
        shutil.copyfile(self.jar, self.stored)

    def tearDown(self):
        self.tmp.cleanup()

    def evaluate(self, log, **kwargs):
        values = dict(returncode=0, elapsed=3.0, seconds=3.0, log_text=log,
                      screenshot=self.screenshot, jar=self.jar, stored_jar=self.stored,
                      suites=[self.suites], timed_out=False)
        values.update(kwargs)
        return SMOKE.evaluate_result(**values)

    def test_frame_counter_or_runtime_text_cannot_fake_elapsed(self):
        status, reasons, _ = self.evaluate("Runtime: 01m09s")
        self.assertEqual(status, "INCONCLUSIVE")
        self.assertIn("not_completed", reasons)

    def test_boot_without_install_evidence_is_inconclusive(self):
        log = "BOOT 1 ms"
        status, reasons, _ = self.evaluate(log)
        self.assertEqual(status, "INCONCLUSIVE")
        self.assertIn("not_completed", reasons)
        self.assertNotIn("missing_BOOT", reasons)

    def test_real_elapsed_clock_is_checked(self):
        log = "[micromidp] installed\nBOOT 1 ms"
        status, reasons, _ = self.evaluate(log, elapsed=0.1)
        self.assertEqual(status, "INCONCLUSIVE")
        self.assertIn("insufficient_runtime", reasons)

    def test_timeout_is_inconclusive(self):
        log = "[micromidp] installed\nBOOT 1 ms"
        status, reasons, _ = self.evaluate(log, timed_out=True)
        self.assertEqual(status, "INCONCLUSIVE")
        self.assertIn("test_timeout", reasons)

    def test_invalid_observation_precedes_application_failure(self):
        log = "[micromidp] installed\nBOOT\n[APPTEST] FAIL\n"
        status, reasons, _ = self.evaluate(log, returncode=7, elapsed=0.1)
        self.assertEqual(status, "INCONCLUSIVE")
        self.assertIn("insufficient_runtime", reasons)

    def test_unsafe_serialized_settings_are_rejected(self):
        config = {"vrr_runloop_enable": "false", "fastforward_ratio": "1.0"}
        config.update(SMOKE.REQUIRED_CONFIG)
        config["vrr_runloop_enable"] = "false"
        self.assertIn("unsafe_config_vrr_runloop_enable=false", SMOKE.validate_config(config))
        config.pop("vrr_runloop_enable")
        self.assertIn("missing_config_vrr_runloop_enable", SMOKE.validate_config(config))
        config["vrr_runloop_enable"] = "true"
        config["fastforward_ratio"] = "0"
        self.assertIn("invalid_fastforward_ratio", SMOKE.validate_config(config))

    def test_positive_evidence_passes(self):
        log = "[micromidp] installed\ninstall finished: suite\nBOOT 10 ms"
        status, reasons, _ = self.evaluate(log)
        self.assertEqual(status, "PASS")
        self.assertEqual(reasons, [])

    def test_stored_jar_mismatch_fails(self):
        self.stored.write_bytes(b"different")
        log = "[micromidp] installed\nBOOT 10 ms"
        status, reasons, _ = self.evaluate(log)
        self.assertEqual(status, "FAIL")
        self.assertIn("stored_jar_hash_mismatch", reasons)

    def test_optional_literal_markers_are_generic(self):
        log = "[micromidp] installed\nBOOT\n[SIZE] mode=default\n"
        status, reasons, _ = self.evaluate(log, expect_log=["[SIZE] mode="])
        self.assertEqual(status, "PASS")
        self.assertEqual(reasons, [])

    def test_missing_expected_marker_is_inconclusive(self):
        status, reasons, _ = self.evaluate("[micromidp] installed\nBOOT\n",
                                            expect_log=["[SIZE] mode="])
        self.assertEqual(status, "INCONCLUSIVE")
        self.assertIn("missing_expected_marker:[SIZE] mode=", reasons)

    def test_failure_marker_fails_valid_observation(self):
        status, reasons, _ = self.evaluate("[micromidp] installed\nBOOT\n[APPTEST] FAIL\n",
                                            fail_log=["[APPTEST] FAIL"])
        self.assertEqual(status, "FAIL")
        self.assertIn("failure_marker:[APPTEST] FAIL", reasons)

    def test_failure_marker_cannot_override_invalid_observation(self):
        status, reasons, _ = self.evaluate("[micromidp] installed\nBOOT\n[APPTEST] FAIL\n",
                                            elapsed=0.1, fail_log=["[APPTEST] FAIL"])
        self.assertEqual(status, "INCONCLUSIVE")
        self.assertIn("insufficient_runtime", reasons)

    def test_exact_runtime_is_frontend_accounting(self):
        entries, unknown = SMOKE.parse_frontend_runtime(
            "[INFO] [Runtime] Content ran for a total of: 00 hours, 01 minutes, 09 seconds.\n",
            "retroarch.log")
        self.assertEqual([entry["seconds"] for entry in entries], [69])
        self.assertEqual(entries[0]["metric"], "frontend content accounting (not wall time)")
        self.assertEqual(unknown, [])

    def test_corrected_runtime_label_is_frontend_accounting(self):
        entries, unknown = SMOKE.parse_frontend_runtime(
            "[INFO] [Runtime] Content time (NOT elapsed): 00 hours, 01 minutes, 09 seconds.\n",
            "retroarch.log")
        self.assertEqual([entry["seconds"] for entry in entries], [69])
        self.assertEqual(unknown, [])

    def test_normalized_corrected_runtime_label_has_same_semantics(self):
        normalized = SMOKE.normalize_frontend_log(
            "[Runtime] Content time (NOT elapsed): 00 hours, 01 minutes, 09 seconds.\n",
            "retroarch.log")
        self.assertIn("frontend content accounting (not wall time): 00 hours, 01 minutes, 09 seconds.", normalized)

    def test_multiple_sessions_are_kept_and_unknown_runtime_is_labeled(self):
        text = ("[Runtime] Content ran for a total of: 00 hours, 00 minutes, 02 seconds.\n"
                "[Runtime] Content ran for a total of: 00 hours, 00 minutes, 03 seconds.\n"
                "Runtime: 01m09s\n")
        entries, unknown = SMOKE.parse_frontend_runtime(text, "stdout.log")
        self.assertEqual([entry["seconds"] for entry in entries], [2, 3])
        self.assertEqual(len(unknown), 1)
        self.assertIn("unverified frontend runtime metric", unknown[0]["metric"])

    def test_runtime_detector_ignores_paths_and_arbitrary_sentences(self):
        text = ('[INFO] [Override] Redirecting save file to "/tmp/runtime-report-linux/save"\n'
                '[libretro INFO] config C:/tmp/micromidp-runtime-report-windows/system\n'
                'Runtime: 01m09s\n')
        entries, unknown = SMOKE.parse_frontend_runtime(text, "stdout.log")
        self.assertEqual(entries, [])
        self.assertEqual(len(unknown), 1)
        self.assertEqual(unknown[0]["line"], 3)

    def test_normalized_log_does_not_repeat_upstream_runtime_phrase(self):
        normalized = SMOKE.normalize_frontend_log(
            "[Runtime] Content ran for a total of: 00 hours, 01 minutes, 09 seconds.\n",
            "retroarch.log")
        self.assertIn("frontend content accounting (not wall time): 00 hours, 01 minutes, 09 seconds.", normalized)
        self.assertNotIn("Content ran for a total of:", normalized)

    def test_primary_runtime_source_prevents_mirrored_sum(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            primary = root / "retroarch.log"
            stdout = root / "stdout.log"
            primary.write_text("[Runtime] Content ran for a total of: 00 hours, 00 minutes, 02 seconds.\n")
            stdout.write_text(primary.read_text())
            selected, text = SMOKE.select_runtime_source([(primary, primary.read_text()), (stdout, stdout.read_text())])
            entries, _ = SMOKE.parse_frontend_runtime(text, str(selected))
            self.assertEqual(selected, primary)
            self.assertEqual([entry["seconds"] for entry in entries], [2])

    def test_empty_primary_log_falls_back_to_runtime_stream(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            primary = root / "retroarch.log"
            stderr = root / "stderr.log"
            primary.write_text("")
            stderr.write_text("[INFO] [Runtime] Content ran for a total of: 00 hours, 01 minutes, 09 seconds.\n")
            selected, text = SMOKE.select_runtime_source(
                [(primary, primary.read_text()), (stderr, stderr.read_text())])
            self.assertEqual(selected, stderr)
            self.assertEqual(SMOKE.parse_frontend_runtime(text, str(selected))[0][0]["seconds"], 69)


class LibretroSmokeSubprocessTest(unittest.TestCase):
    def test_unsafe_config_is_rejected_before_popen(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            template = root / "template" / "micromidp" / "appdb"
            template.mkdir(parents=True)
            jar = root / "input.jar"
            jar.write_bytes(b"jar")
            case = root / "case"
            original = SMOKE.build_config

            def unsafe(*args):
                config = original(*args)
                config["vrr_runloop_enable"] = "false"
                return config

            with mock.patch.object(SMOKE, "build_config", side_effect=unsafe), \
                    mock.patch.object(SMOKE.subprocess, "Popen") as popen, \
                    contextlib.redirect_stdout(io.StringIO()):
                code = SMOKE.main(["--retroarch", sys.executable, "--core", jar,
                                   "--system-template", root / "template", "--jar", jar,
                                   "--case-dir", case, "--seconds", "3"])
            result = json.loads((case / "result.json").read_text())
            self.assertEqual(code, 2)
            self.assertEqual(result["test_validity"], "INVALID")
            self.assertEqual(result["application_result"], "NOT_EVALUATED")
            self.assertIn("unsafe_config_vrr_runloop_enable=false", result["reasons"])
            popen.assert_not_called()

    def test_serialized_config_is_validated_after_builder(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            template = root / "template" / "micromidp" / "appdb"
            template.mkdir(parents=True)
            jar = root / "input.jar"
            jar.write_bytes(b"jar")
            case = root / "case"
            original = SMOKE.build_config

            def serialized_mutation(*args):
                config = original(*args)
                self.assertEqual(config["vrr_runloop_enable"], "true")
                config["log_verbosity"] = 'true"\nvrr_runloop_enable = "false'
                return config

            with mock.patch.object(SMOKE, "build_config", side_effect=serialized_mutation), \
                    mock.patch.object(SMOKE.subprocess, "Popen") as popen, \
                    contextlib.redirect_stdout(io.StringIO()):
                code = SMOKE.main(["--retroarch", sys.executable, "--core", jar,
                                   "--system-template", root / "template", "--jar", jar,
                                   "--case-dir", case, "--seconds", "3"])
            result = json.loads((case / "result.json").read_text())
            self.assertEqual(code, 2)
            self.assertEqual(result["test_validity"], "INVALID")
            self.assertEqual(result["application_result"], "NOT_EVALUATED")
            self.assertIn("unsafe_config_vrr_runloop_enable=false", result["reasons"])
            popen.assert_not_called()

    def test_cli_uses_real_child_lifetime_and_writes_result(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            template = root / "template" / "micromidp" / "appdb"
            template.mkdir(parents=True)
            jar = root / "input.jar"
            jar.write_bytes(b"jar")
            fake = root / "fake_frontend.py"
            fake.write_text(textwrap.dedent("""
                import configparser, pathlib, shutil, sys, time
                args = sys.argv[1:]
                cfg = pathlib.Path(args[args.index('-c') + 1])
                values = {}
                for line in cfg.read_text().splitlines():
                    if ' = ' in line:
                        key, value = line.split(' = ', 1); values[key] = value.strip('"')
                system = pathlib.Path(values['system_directory']) / 'micromidp' / 'appdb'
                system.mkdir(parents=True, exist_ok=True)
                save = pathlib.Path(values['savefile_directory']) / 'micromidp' / 'suites'
                save.mkdir(parents=True, exist_ok=True)
                shutil.copyfile(args[-1], save / '00000002.jar')
                (save / '_suites.dat').write_bytes(b'suite')
                pathlib.Path(values['system_directory'], 'micromidp.log').write_text(
                    '[micromidp] installed\\ninstall finished: suite\\nBOOT 10 ms\\n'
                    '[SIZE] mode=default\\n')
                shot = pathlib.Path(args[args.index('--max-frames-ss-path') + 1])
                shot.write_bytes(b'png')
                time.sleep(2.5)
            """), encoding="utf-8")
            case = root / "case"
            options = root / "options.cfg"
            options.write_text('micromidp_screen = "240x320"\ncustom = "keep"\n', encoding="utf-8")
            command = [sys.executable, str(ROOT / "scripts/run-libretro-smoke.py"),
                       "--retroarch", sys.executable, "--core", fake,
                       "--system-template", root / "template", "--jar", jar,
                       "--case-dir", case, "--seconds", "3", "--expect-log", "[SIZE] mode=default",
                       "--core-options", options]
            real_popen = subprocess.Popen
            def launch(command_line, **kwargs):
                return real_popen([sys.executable, str(fake)] + command_line[1:], **kwargs)
            started = time.monotonic()
            with mock.patch.object(SMOKE.subprocess, "Popen", side_effect=launch):
                with contextlib.redirect_stdout(io.StringIO()):
                    code = SMOKE.main(command[2:])
            self.assertGreaterEqual(time.monotonic() - started, 2.0)
            self.assertEqual(code, 0)
            result = json.loads((case / "result.json").read_text())
            self.assertEqual(result["status"], "PASS")
            self.assertEqual(result["expected_log_markers"], ["[SIZE] mode=default"])
            self.assertEqual((case / "core-options.cfg").read_text(), options.read_text())
            self.assertEqual(options.read_text(), 'micromidp_screen = "240x320"\ncustom = "keep"\n')
            diagnostics = (case / "logs" / "diagnostics.log").read_text()
            self.assertIn("final status: PASS; test_validity: VALID; application_result: PASS; reasons: none", diagnostics)
            self.assertIn("--- source: " + (case / "system" / "micromidp.log").resolve().as_posix() + " ---", diagnostics)

    def test_runtime_text_and_short_exit_are_inconclusive_via_main(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            template = root / "template" / "micromidp" / "appdb"
            template.mkdir(parents=True)
            jar = root / "input.jar"
            jar.write_bytes(b"jar")
            fake = root / "short_frontend.py"
            fake.write_text("print('[INFO] [Runtime] Content ran for a total of: 00 hours, 01 minutes, 09 seconds.', flush=True)\n", encoding="utf-8")
            case = root / "case"
            command = ["--retroarch", sys.executable, "--core", fake,
                       "--system-template", root / "template", "--jar", jar,
                       "--case-dir", case, "--seconds", "3"]
            real_popen = subprocess.Popen
            def launch(command_line, **kwargs):
                return real_popen([sys.executable, str(fake)] + command_line[1:], **kwargs)
            with mock.patch.object(SMOKE.subprocess, "Popen", side_effect=launch):
                with contextlib.redirect_stdout(io.StringIO()):
                    code = SMOKE.main(command)
            result = json.loads((case / "result.json").read_text())
            self.assertEqual(code, 2)
            self.assertEqual(result["status"], "INCONCLUSIVE")
            self.assertIn("insufficient_runtime", result["reasons"])
            self.assertEqual(result["frontend_runtime"][0]["seconds"], 69)
            diagnostics = (case / "logs" / "diagnostics.log").read_text()
            self.assertIn("process wall time measured with time.monotonic", diagnostics)
            self.assertIn("frontend content accounting (not wall time): 00 hours, 01 minutes, 09 seconds.", diagnostics)
            self.assertNotIn("Content ran for a total of:", diagnostics)

    def test_full_semantic_evidence_cannot_override_short_observation(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            (root / "template" / "micromidp" / "appdb").mkdir(parents=True)
            jar = root / "input.jar"
            jar.write_bytes(b"jar")
            fake = root / "instant_frontend.py"
            fake.write_text(textwrap.dedent("""
                import pathlib, shutil, sys
                args = sys.argv[1:]
                cfg = pathlib.Path(args[args.index('-c') + 1])
                values = dict(line.split(' = ', 1) for line in cfg.read_text().splitlines() if ' = ' in line)
                values = {key: value.strip('\\\"') for key, value in values.items()}
                save = pathlib.Path(values['savefile_directory']) / 'micromidp' / 'suites'
                save.mkdir(parents=True)
                shutil.copyfile(args[-1], save / '00000002.jar')
                (save / '_suites.dat').write_bytes(b'suite')
                pathlib.Path(values['system_directory'], 'micromidp.log').write_text(
                    '[micromidp] installed\\nBOOT\\n[SIZE] mode=default\\n')
                pathlib.Path(args[args.index('--max-frames-ss-path') + 1]).write_bytes(b'png')
                print('[Runtime] Content ran for a total of: 00 hours, 01 minutes, 09 seconds.', flush=True)
            """), encoding="utf-8")
            real_popen = subprocess.Popen
            def launch(command_line, **kwargs):
                return real_popen([sys.executable, str(fake)] + command_line[1:], **kwargs)
            with mock.patch.object(SMOKE.subprocess, "Popen", side_effect=launch), \
                    contextlib.redirect_stdout(io.StringIO()):
                code = SMOKE.main(["--retroarch", sys.executable, "--core", fake,
                                   "--system-template", root / "template", "--jar", jar,
                                   "--case-dir", root / "case", "--seconds", "3"])
            result = json.loads((root / "case" / "result.json").read_text())
            self.assertEqual(code, 2)
            self.assertEqual(result["status"], "INCONCLUSIVE")
            self.assertEqual(result["test_validity"], "INVALID")
            self.assertEqual(result["application_result"], "NOT_EVALUATED")
            self.assertIn("insufficient_runtime", result["reasons"])

    def test_outer_deadline_invalidates_and_reaps_child(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            (root / "template" / "micromidp" / "appdb").mkdir(parents=True)
            jar = root / "input.jar"
            jar.write_bytes(b"jar")
            child = mock.Mock()
            child.wait.side_effect = [subprocess.TimeoutExpired("fake", 13), 9]
            with mock.patch.object(SMOKE.subprocess, "Popen", return_value=child), \
                    contextlib.redirect_stdout(io.StringIO()):
                code = SMOKE.main(["--retroarch", sys.executable, "--core", jar,
                                   "--system-template", root / "template", "--jar", jar,
                                   "--case-dir", root / "case", "--seconds", "3"])
            result = json.loads((root / "case" / "result.json").read_text())
            self.assertEqual(code, 2)
            self.assertEqual(result["test_validity"], "INVALID")
            self.assertEqual(result["application_result"], "NOT_EVALUATED")
            self.assertIn("test_timeout", result["reasons"])
            child.kill.assert_called_once_with()
            self.assertEqual(child.wait.call_count, 2)


if __name__ == "__main__":
    unittest.main()
