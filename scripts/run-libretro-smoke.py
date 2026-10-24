#!/usr/bin/env python3
"""Run a fresh-install application smoke test with bounded, real wall time."""

import argparse
import hashlib
import json
import math
import re
from pathlib import Path
import shutil
import subprocess
import sys
import time


UPSTREAM_RUNTIME = re.compile(
    r"^(?P<prefix>.*?)(?P<label>\[Runtime\]\s+(?:Content ran for a total of:|Content time \(NOT elapsed\):))\s*"
    r"(?P<hours>\d+)\s+hours?,\s+(?P<minutes>\d+)\s+minutes?,\s+"
    r"(?P<seconds>\d+)\s+seconds?\.\s*$"
)
UNKNOWN_RUNTIME = re.compile(
    r"^\s*(?:(?:\[[^\]]+\])\s*)*(?:Runtime\b|\[Runtime\])",
    re.IGNORECASE)


def sha256(path):
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def slash(path):
    return str(path).replace("\\", "/")


def parse_frontend_runtime(text, source):
    """Return frontend accounting entries without treating them as wall time."""
    entries = []
    unknown = []
    for line_number, line in enumerate(text.splitlines(), 1):
        match = UPSTREAM_RUNTIME.match(line)
        if match:
            seconds = (int(match["hours"]) * 3600 + int(match["minutes"]) * 60
                       + int(match["seconds"]))
            entries.append({
                "source": source,
                "line": line_number,
                "seconds": seconds,
                "text": line,
                "metric": "frontend content accounting (not wall time)",
            })
        elif UNKNOWN_RUNTIME.search(line):
            unknown.append({
                "source": source,
                "line": line_number,
                "text": line,
                "metric": "unverified frontend runtime metric; not used as measured wall time",
            })
    return entries, unknown


def normalize_frontend_log(text, source):
    """Label known and unknown frontend timing lines in derived diagnostics."""
    lines = []
    for line in text.splitlines():
        match = UPSTREAM_RUNTIME.match(line)
        if match:
            duration = ("%s hours, %s minutes, %s seconds" %
                        (match["hours"], match["minutes"], match["seconds"]))
            prefix = match["prefix"]
            lines.append("%s[Runtime] frontend content accounting (not wall time): %s."
                         % (prefix, duration))
        elif UNKNOWN_RUNTIME.search(line):
            lines.append("[diagnostic] unverified frontend runtime metric; not used as measured wall time: %s" % line)
        else:
            lines.append(line)
    return "--- source: %s ---\n%s" % (source, "\n".join(lines))


def select_runtime_source(log_files):
    """Prefer RetroArch's primary log and otherwise choose one stream."""
    existing = [(path, text) for path, text in log_files if path.exists()]
    if not existing:
        return None, ""
    primary = next(((path, text) for path, text in existing
                    if path.name == "retroarch.log"
                    and (parse_frontend_runtime(text, slash(path))[0]
                         or parse_frontend_runtime(text, slash(path))[1])), None)
    if primary is not None:
        return primary
    for path, text in existing:
        entries, unknown = parse_frontend_runtime(text, slash(path))
        if entries or unknown:
            return path, text
    return existing[0]


def write_diagnostics(path, *, elapsed, seconds, timed_out, returncode,
                      selected_source, selected_text, log_files, status, reasons,
                      test_validity="VALID", application_result=None):
    entries, unknown = parse_frontend_runtime(
        selected_text, slash(selected_source) if selected_source else "none")
    frontend = entries + unknown
    accounted = ", ".join("%ss" % entry["seconds"] for entry in entries) or "unavailable"
    deadline = seconds + 10
    lines = [
        "timing: process wall time measured with time.monotonic = %.6fs; deadline = %.6fs; scope = frontend process lifetime; frontend content accounting (not wall time) = %s"
        % (elapsed, deadline, accounted),
        "status inputs: configured_seconds = %.6f; timed_out = %s; returncode = %s"
        % (seconds, str(timed_out).lower(), returncode),
        "final status: %s; test_validity: %s; application_result: %s; reasons: %s"
        % (status, test_validity, application_result or status, ", ".join(reasons) or "none"),
    ]
    if selected_source is None:
        lines.append("frontend runtime source: unavailable")
    else:
        lines.append("frontend runtime source: %s (selected once; mirrored streams are not summed)"
                     % slash(selected_source))
    for source, text in log_files:
        lines.append(normalize_frontend_log(text, slash(source)))
    path.write_text("\n".join(lines) + "\n", encoding="utf-8")
    return frontend


def evaluate_result(*, returncode, elapsed, seconds, log_text, screenshot, jar,
                    stored_jar, suites, timed_out=False, expect_log=(), fail_log=()):
    minimum = seconds * 0.8
    reasons = []
    invalid_observation = timed_out or elapsed < minimum
    if timed_out:
        status = "INCONCLUSIVE"
        reasons.append("test_timeout")
    elif elapsed < minimum:
        status = "INCONCLUSIVE"
        reasons.append("insufficient_runtime")
    elif returncode != 0:
        status = "FAIL"
        reasons.append("frontend_exit_%s" % returncode)
    else:
        status = "PASS"
    # A short observation or an outer deadline invalidates the test before any
    # application evidence is interpreted, including a non-zero exit.
    if invalid_observation:
        status = "INCONCLUSIVE"
    if not re_search(log_text, r"(?:\[micromidp\]\s+installed\b|install finished:|succesfully installed, ID:)"):
        status = "INCONCLUSIVE" if status != "FAIL" else status
        reasons.append("not_completed")
    for marker in ("BOOT",):
        if marker not in log_text:
            status = "INCONCLUSIVE" if status != "FAIL" else status
            reasons.append("missing_%s" % marker.replace(" ", "_"))
    if not invalid_observation:
        for marker in fail_log:
            if marker in log_text:
                status = "FAIL"
                reasons.append("failure_marker:%s" % marker)
    for marker in expect_log:
        if marker not in log_text:
            status = "INCONCLUSIVE" if status != "FAIL" else status
            reasons.append("missing_expected_marker:%s" % marker)
    if not suites or not any(p.stat().st_size > 0 for p in suites):
        status = "INCONCLUSIVE" if status != "FAIL" else status
        reasons.append("missing_positive_suites_dat")
    if stored_jar is None:
        status = "INCONCLUSIVE" if status != "FAIL" else status
        reasons.append("missing_stored_jar")
    elif sha256(stored_jar) != sha256(jar):
        status = "FAIL"
        reasons.append("stored_jar_hash_mismatch")
    if not screenshot.is_file() or screenshot.stat().st_size == 0:
        status = "INCONCLUSIVE" if status != "FAIL" else status
        reasons.append("missing_final_screenshot")
    if invalid_observation:
        status = "INCONCLUSIVE"
    return status, sorted(set(reasons)), minimum


def re_search(text, pattern):
    import re
    return re.search(pattern, text, re.MULTILINE) is not None


def find_storage(save):
    found = []
    for suite_file in save.rglob("_suites.dat"):
        jar = suite_file.parent / "00000002.jar"
        if suite_file.is_file() and jar.is_file():
            found.append((suite_file.parent, jar, suite_file))
    return found


def parser():
    p = argparse.ArgumentParser()
    p.add_argument("--retroarch", required=True, type=Path)
    p.add_argument("--core", required=True, type=Path)
    p.add_argument("--system-template", required=True, type=Path)
    p.add_argument("--jar", required=True, type=Path)
    p.add_argument("--case-dir", required=True, type=Path)
    p.add_argument("--seconds", type=float, default=10.0)
    p.add_argument("--expect-log", action="append", default=[],
                   help="literal log marker required for a valid application result")
    p.add_argument("--fail-log", action="append", default=[],
                   help="literal log marker that makes a valid application result fail")
    p.add_argument("--core-options", type=Path,
                   help="optional core options file copied into the private case")
    return p


REQUIRED_CONFIG = {
    "video_driver": "null",
    "audio_driver": "null",
    "audio_enable": "false",
    "video_vsync": "false",
    "vrr_runloop_enable": "true",
    "fastforward_ratio": "1.0",
    "pause_nonactive": "false",
    "pause_on_disconnect": "false",
    "auto_overrides_enable": "false",
    "auto_remaps_enable": "false",
}


def build_config(case_system, case, options):
    """Build the private, paced headless configuration used by the runner."""
    return {
        "config_save_on_exit": "false", "video_driver": "null", "audio_driver": "null",
        "audio_enable": "false", "video_vsync": "false", "vrr_runloop_enable": "true",
        "fastforward_ratio": "1.0", "pause_nonactive": "false", "pause_on_disconnect": "false",
        "menu_driver": "rgui", "input_driver": "null", "input_joypad_driver": "null",
        "system_directory": slash(case_system), "savefile_directory": slash(case / "save"),
        "savestate_directory": slash(case / "states"), "screenshot_directory": slash(case / "screenshots"),
        "core_options_path": slash(options), "global_core_options": "true",
        "rgui_config_directory": slash(case / "config"),
        "auto_overrides_enable": "false", "auto_remaps_enable": "false",
        "content_history_path": slash(case / "history.lpl"), "content_history_size": "0",
        "history_list_enable": "false", "content_runtime_log": "false",
        "content_runtime_log_aggregate": "false", "log_verbosity": "true",
    }


def parse_config(text):
    values = {}
    for line in text.splitlines():
        if " = " in line:
            key, value = line.split(" = ", 1)
            values[key.strip()] = value.strip().strip('"')
    return values


def validate_config(config):
    reasons = []
    for key, expected in REQUIRED_CONFIG.items():
        if key not in config:
            reasons.append("missing_config_%s" % key)
        elif str(config[key]).lower() != expected:
            reasons.append("unsafe_config_%s=%s" % (key, config[key]))
    try:
        ratio = float(config.get("fastforward_ratio", "nan"))
    except (TypeError, ValueError):
        ratio = math.nan
    if not math.isfinite(ratio) or ratio <= 0:
        reasons.append("invalid_fastforward_ratio")
    return sorted(set(reasons))


def write_result(path, result):
    path.write_text(json.dumps(result, indent=2, sort_keys=True) + "\n", encoding="utf-8")


def write_preflight_result(case, command, cfg, reasons, core, jar, options, seconds,
                           expect_log, fail_log, options_source):
    diagnostics = case / "logs" / "diagnostics.log"
    diagnostics.write_text(
        "test validity: INVALID; application result: NOT_EVALUATED\n"
        "final status: INCONCLUSIVE; reasons: %s\n" % ", ".join(reasons), encoding="utf-8")
    result = {
        "status": "INCONCLUSIVE", "test_validity": "INVALID",
        "application_result": "NOT_EVALUATED", "reasons": reasons,
        "elapsed_seconds": None, "clock": "time.monotonic",
        "elapsed_scope": "frontend process wall time", "configured_seconds": seconds,
        "minimum_seconds": seconds * 0.8, "deadline_seconds": seconds + 10,
        "returncode": None, "frontend_runtime": [],
        "frontend_runtime_semantics": "Runtime text is not a wall clock.",
        "diagnostics": slash(diagnostics), "core_sha256": sha256(core),
        "jar_sha256": sha256(jar), "settings": cfg,
        "core_options": options.read_text(encoding="utf-8"),
        "core_options_source": slash(options_source) if options_source else None,
        "expected_log_markers": list(expect_log), "failure_log_markers": list(fail_log),
        "command": command, "stdout": slash(case / "logs" / "stdout.log"),
        "stderr": slash(case / "logs" / "stderr.log"),
        "screenshot": slash(case / "screenshots" / "final.png"),
    }
    write_result(case / "result.json", result)
    print("status: INCONCLUSIVE; test_validity: INVALID; application_result: NOT_EVALUATED")
    print("harness errors: %s" % ", ".join(reasons))
    print("result: %s" % slash(case / "result.json"))


def main(argv=None):
    args = parser().parse_args([str(value) for value in argv] if argv is not None else None)
    if not math.isfinite(args.seconds) or args.seconds < 3:
        raise SystemExit("--seconds must be a finite number of at least 3")
    for path in (args.retroarch, args.core, args.system_template, args.jar):
        if not path.exists():
            raise SystemExit("missing input: %s" % path)
    source = args.system_template.resolve()
    case = args.case_dir.resolve()
    if case.exists():
        raise SystemExit("case directory must not already exist: %s" % case)
    if case == source or case.is_relative_to(source) or source.is_relative_to(case):
        raise SystemExit("case directory and system template must be separate")
    case.mkdir(parents=True)
    template_appdb = source / "micromidp" / "appdb"
    forbidden = []
    for entry in source.rglob("*"):
        if not entry.is_file():
            continue
        if entry.name in ("_suites.dat", "index", "micromidp-index.txt", "appdbjar"):
            forbidden.append(entry)
        elif template_appdb in entry.parents and entry.name.endswith(".jar"):
            forbidden.append(entry)
    if forbidden:
        raise SystemExit("system template contains installed appdb data: %s" % forbidden[0])
    case_system = case / "system"
    shutil.copytree(source, case_system)
    for name in ("save", "states", "screenshots", "logs", "config"):
        (case / name).mkdir()
    options = case / "core-options.cfg"
    if args.core_options is not None:
        if not args.core_options.is_file():
            raise SystemExit("missing core options: %s" % args.core_options)
        shutil.copyfile(args.core_options, options)
    else:
        options.write_text(
            'micromidp_screen = "240x320"\n'
            'micromidp_scale = "Dot by dot (1:1)"\n'
            'micromidp_keypad = "disabled"\n'
            'micromidp_pool = "4 MB"\n'
            'micromidp_heap = "2 MB"\n', encoding="utf-8")
    cfg = build_config(case_system, case, options)
    config_path = case / "retroarch.cfg"
    config_path.write_text("\n".join('%s = "%s"' % item for item in cfg.items()) + "\n", encoding="utf-8")
    preflight_reasons = validate_config(parse_config(config_path.read_text(encoding="utf-8")))
    frames = max(1, math.ceil(args.seconds * 60))
    screenshot = case / "screenshots" / "final.png"
    stdout = case / "logs" / "stdout.log"
    stderr = case / "logs" / "stderr.log"
    command = [str(args.retroarch), "-v", "-c", str(config_path), "-L", str(args.core),
               "--log-file", str(case / "logs" / "retroarch.log"), "--max-frames", str(frames),
               "--max-frames-ss", "--max-frames-ss-path", str(screenshot), str(args.jar)]
    (case / "command.json").write_text(json.dumps(command, indent=2), encoding="utf-8")
    if preflight_reasons:
        write_preflight_result(case, command, cfg, preflight_reasons, args.core, args.jar, options, args.seconds,
                               args.expect_log, args.fail_log, args.core_options)
        return 2
    start = time.monotonic()
    timed_out = False
    with stdout.open("w", encoding="utf-8") as out, stderr.open("w", encoding="utf-8") as err:
        child = subprocess.Popen(command, stdout=out, stderr=err, shell=False)
        try:
            returncode = child.wait(timeout=args.seconds + 10)
        except subprocess.TimeoutExpired:
            timed_out = True
            child.kill()
            returncode = child.wait()
    elapsed = time.monotonic() - start
    log_paths = [stdout, stderr, case / "logs" / "retroarch.log"]
    log_paths.extend(case_system.rglob("*.log"))
    log_files = [(p, p.read_text(errors="replace")) for p in log_paths if p.exists()]
    log_text = "\n".join(text for _, text in log_files)
    selected_source, selected_text = select_runtime_source(log_files)
    storage = find_storage(case / "save")
    suites = [entry[2] for entry in storage]
    stored_jar = storage[0][1] if len(storage) == 1 else None
    status, reasons, minimum = evaluate_result(returncode=returncode, elapsed=elapsed, seconds=args.seconds,
        log_text=log_text, screenshot=screenshot, jar=args.jar, stored_jar=stored_jar,
        suites=suites, timed_out=timed_out, expect_log=args.expect_log, fail_log=args.fail_log)
    test_validity = "INVALID" if (timed_out or elapsed < minimum) else "VALID"
    application_result = "NOT_EVALUATED" if test_validity == "INVALID" else status
    diagnostics = case / "logs" / "diagnostics.log"
    frontend_runtime = write_diagnostics(
        diagnostics, elapsed=elapsed, seconds=args.seconds, timed_out=timed_out,
        returncode=returncode, selected_source=selected_source,
        selected_text=selected_text, log_files=log_files, status=status,
        reasons=reasons, test_validity=test_validity,
        application_result=application_result)
    result = {"status": status, "test_validity": test_validity,
              "application_result": application_result, "reasons": reasons, "elapsed_seconds": elapsed,
              "clock": "time.monotonic", "elapsed_scope": "frontend process wall time",
              "configured_seconds": args.seconds, "minimum_seconds": minimum,
              "deadline_seconds": args.seconds + 10, "returncode": returncode,
              "frontend_runtime": frontend_runtime,
              "frontend_runtime_semantics": ("Known RetroArch entries are content accounting; unknown entries have "
                                             "unverified semantics. Neither replaces measured process wall time."),
              "diagnostics": slash(diagnostics),
              "core_sha256": sha256(args.core), "jar_sha256": sha256(args.jar),
              "settings": cfg, "core_options": options.read_text(encoding="utf-8"),
              "core_options_source": slash(args.core_options.resolve()) if args.core_options else None,
              "expected_log_markers": list(args.expect_log),
              "failure_log_markers": list(args.fail_log),
              "stored_jar_sha256": sha256(stored_jar) if stored_jar else None,
              "stdout": slash(stdout), "stderr": slash(stderr),
              "screenshot": slash(screenshot), "stored_jar": slash(stored_jar) if stored_jar else None}
    write_result(case / "result.json", result)
    print("timing: process wall time %.6fs (time.monotonic); deadline %.6fs; frontend content accounting is not wall time"
          % (elapsed, args.seconds + 10))
    accounted_stdout = ", ".join("%ss" % entry["seconds"] for entry in frontend_runtime
                                  if "seconds" in entry) or "unavailable"
    print("frontend content accounting (not wall time): %s" % accounted_stdout)
    print("status: %s; test_validity: %s; application_result: %s; diagnostics: %s"
          % (status, test_validity, application_result, slash(diagnostics)))
    print("result: %s" % slash(case / "result.json"))
    return 0 if status == "PASS" else (2 if status == "INCONCLUSIVE" else 1)


if __name__ == "__main__":
    sys.exit(main())
