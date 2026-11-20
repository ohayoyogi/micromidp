#!/usr/bin/env python3
"""End-to-end check of micromidp-linuxdev on the simulated panel.

Runs the real VM with real MIDlets, drives it through a command pipe and a replayed evdev
stream, and checks what reaches the screen and stdout:

  1. install and run size.jar; the frame is scaled and centred with black borders
  2. a key (tap DIGIT_5) changes the MIDlet's screen
  3. lid closed blanks the panel and pauses; lid open resumes and redraws the same picture
  4. END exits, and --on-exit quit ends the process
  5. a second start runs the installed suite without reinstalling
  6. raw input_event records through the KYF31 keymap reach the MIDlet, END included
  7. rms.jar: a record written in one run is read back in the next
  8. audiotest.jar with the WAV output: every MMAPI check passes, the file holds sound,
     and the output ran at the real-time rate; frozen mid-clip, nothing runs and the
     clip resumes where it stopped
  9. the launcher contract: --install-only, --list-suites, exit codes, and the hand-over
     a launcher does around a dialog (input off/on, display off/on, freeze/thaw)
 10. a suite launched from the manager with OK still held keeps running
 11. a crash notifies "crash signal=N" and still ends by that signal

Usage: smoke.py --runtime DIR --jar size.jar [--rms-jar rms.jar]
                [--audio-jar audiotest.jar] --work DIR
"""

import argparse
import os
import queue
import shutil
import signal
import socket
import tempfile
import struct
import subprocess
import sys
import threading
import time
import zipfile


class Frontend:
    def __init__(self, runtime, work, name, args, data="data"):
        self.lines = queue.Queue()
        self.seen = []
        self.err = open(os.path.join(work, name + ".log"), "w")
        cmd = [os.path.join(runtime, "micromidp-linuxdev"),
               "--lib", os.path.join(runtime, "lib"),
               "--data", os.path.join(work, data),
               "--cache", os.path.join(work, "cache"),
               "--display", "sim:480x854,format=xrgb8888",
               "--on-exit", "quit"] + args
        if not any(x == "--audio" for x in args):
            cmd += ["--audio", "none"]
        self.proc = subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                     stderr=self.err, text=True, bufsize=1)
        threading.Thread(target=self._reader, daemon=True).start()

    def _reader(self):
        for line in self.proc.stdout:
            self.lines.put(line.rstrip("\n"))
        self.lines.put(None)

    def send(self, text):
        self.proc.stdin.write(text + "\n")
        self.proc.stdin.flush()

    def expect(self, needle, timeout=30):
        deadline = time.time() + timeout
        while time.time() < deadline:
            try:
                line = self.lines.get(timeout=max(0.05, deadline - time.time()))
            except queue.Empty:
                break
            if line is None:
                break
            self.seen.append(line)
            if needle in line:
                return line
        raise AssertionError("did not see %r; last lines:\n  %s"
                             % (needle, "\n  ".join(self.seen[-15:])))

    def absent(self, needle, seconds):
        """Fail if needle appears within the next few seconds."""
        deadline = time.time() + seconds
        while time.time() < deadline:
            try:
                line = self.lines.get(timeout=max(0.05, deadline - time.time()))
            except queue.Empty:
                return
            if line is None:
                return
            self.seen.append(line)
            if needle in line:
                raise AssertionError("saw %r, which must not appear" % line)

    def snap(self, path):
        self.send("snap " + path)
        self.expect("snap " + path)
        return read_ppm(path)

    def finish(self, timeout=20):
        try:
            code = self.proc.wait(timeout=timeout)
        finally:
            if self.proc.poll() is None:
                self.proc.kill()
            self.err.close()
        return code


def read_ppm(path):
    with open(path, "rb") as f:
        data = f.read()
    magic, dims, maxval, pixels = data.split(b"\n", 3)
    assert magic == b"P6" and maxval == b"255"
    w, h = map(int, dims.split())
    return w, h, pixels


def row(img, y):
    w, _, px = img
    return px[y * w * 3:(y + 1) * w * 3]


def is_black(data):
    return not any(data)


def check(cond, what):
    if not cond:
        raise AssertionError(what)
    print("ok  " + what)


def wait_frames(fe, minimum=1, timeout=20):
    deadline = time.time() + timeout
    while time.time() < deadline:
        fe.send("status")
        line = fe.expect("status state=")
        frames = int(line.split("frames=")[1].split()[0])
        if frames >= minimum:
            return frames
        time.sleep(0.3)
    raise AssertionError("no MIDlet frame within %d s" % timeout)


def input_event(etype, code, value):
    # The frontend is always a 32-bit build: struct timeval is two 32-bit fields.
    return struct.pack("<iiHHi", 0, 0, etype, code, value)


def copy_with_midlet_name(source, destination, name):
    """Give a copy of a smoke MIDlet a different suite identity."""
    with zipfile.ZipFile(source, "r") as original, zipfile.ZipFile(destination, "w") as changed:
        found = False
        for entry in original.infolist():
            contents = original.read(entry.filename)
            if entry.filename.upper() == "META-INF/MANIFEST.MF":
                lines = contents.splitlines(keepends=True)
                for i, line in enumerate(lines):
                    if line.lower().startswith(b"midlet-name:"):
                        ending = b"\r\n" if line.endswith(b"\r\n") else b"\n" if line.endswith(b"\n") else b""
                        lines[i] = b"MIDlet-Name: " + name.encode("ascii") + ending
                        found = True
                        break
                contents = b"".join(lines)
            changed.writestr(entry, contents)
    if not found:
        raise AssertionError("the smoke MIDlet manifest has no MIDlet-Name")


EV_SYN, EV_KEY = 0, 1


def dialog_smoke(runtime, work, jar):
    """Exercise the actual socket protocol through the MIDP event queue."""
    run_dir = tempfile.mkdtemp(prefix="mmdlg-")
    path = os.path.join(run_dir, "bananui-input-dialog")
    server = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    server.bind(path)
    server.listen(1)
    server.settimeout(60)
    previous = os.environ.get("XDG_RUNTIME_DIR")
    os.environ["XDG_RUNTIME_DIR"] = run_dir
    fe = Frontend(runtime, work, "dialog-socket", ["--input", "cmd:-", "--app-id", "ime.probe", jar], data="data-dialog")
    conn = None
    try:
        fe.expect("state running", timeout=90)
        fe.expect("[IME] ANY=", timeout=60)
        wait_frames(fe)
        # Open while a multi-tap character is still pending.
        fe.send("tap DIGIT_2")
        fe.send("wait 150")
        fe.send("tap OK")
        conn, _ = server.accept()
        conn.settimeout(30)
        inp = conn.makefile("rb")
        check(inp.readline() == b"hello 1 ime.probe\n", "dialog hello uses app_id")
        conn.sendall(b"hello 1\n")
        def edit(expected):
            line = inp.readline()
            check(line == expected, "dialog request expected %r, received %r" % (expected, line))
            return line.split(b" ", 2)[1]
        edit(b"edit 1 any - 32\tANY\ta\n")
        conn.sendall("open 1\ndone 1\tあ\n".encode("utf-8"))
        fe.expect("ime result id=1")
        fe.expect("[IME] ANY=3042")
        time.sleep(.25)  # allow the previous tap's key release
        fe.send("tap OK")
        edit("edit 2 any - 32\tANY\tあ\n".encode("utf-8"))
        fe.send("tap DOWN")
        check(inp.readline() == b"cancel 2\n", "leaving a field cancels its request")
        conn.sendall(b"cancelled 2\n")
        time.sleep(.5)
        fe.send("tap OK")
        edit(b"edit 3 number - 8\tNUMERIC\t12\n")
        conn.sendall("done 3\tあ\n".encode("utf-8"))
        fe.expect("ime result id=3")
        time.sleep(.3)
        fe.send("tap OK")
        edit(b"edit 4 number - 8\tNUMERIC\t12\n")
        conn.sendall(b"cancelled 4\n")
        fe.expect("ime result id=4")
        time.sleep(.3)
        fe.send("tap OK")
        edit(b"edit 5 number - 8\tNUMERIC\t12\n")
        conn.sendall(b"cancelled 5\n")
        fe.expect("ime result id=5")
        time.sleep(.3)
        fe.send("tap DOWN")
        time.sleep(.5)
        fe.send("tap OK")
        edit(b"edit 6 any password 32\tPASSWORD\t\n")
        conn.sendall(b"cancelled 6\n")
        fe.expect("ime result id=6")
        time.sleep(.3)
        fe.send("tap SOFT1")
        time.sleep(.5)
        fe.send("tap OK")
        edit(b"edit 7 any - 32\tTextBox\t\n")
        conn.sendall("done 7\tか\n".encode("utf-8"))
        fe.expect("ime result id=7")
        fe.expect("[IME] TextBox=304b")
        # Consecutive user edits must each be reported with their own snapshot.
        for key in ("DIGIT_2", "DIGIT_3", "DIGIT_4"):
            fe.send("key %s down" % key)
            fe.send("key %s up" % key)
        fe.expect("[IME] TextBox=304b,0061")
        fe.expect("[IME] TextBox=304b,0061,0064")
        fe.expect("[IME] TextBox=304b,0061,0064,0067")
        time.sleep(.25)
        fe.send("tap OK")
        edit("edit 8 any - 32\tTextBox\tかadg\n".encode("utf-8"))
        fe.send("pause")
        check(inp.readline() == b"cancel 8\n", "pause cancels its dialog request")
        conn.sendall(b"cancelled 8\n")
        fe.expect("pause done")
        fe.send("resume")
        fe.expect("resume done")
        time.sleep(.25)
        fe.send("tap OK")
        edit(b"edit 9 any password 32\tPASSWORD\t\n")
        inp.close()
        conn.close()
        conn = None
        server.close()
        os.unlink(path)
        time.sleep(.5)
        fe.send("tap OK")  # no socket: the existing Java input mode handles SELECT
        time.sleep(.25)
        fe.send("tap DIGIT_2")
        # The probe returns to its Form on resume, retaining the PASSWORD focus.
        fe.expect("[IME] PASSWORD=0061")
        check(True, "disconnect falls back to ordinary multi-tap input")
        fe.send("quit")
        fe.expect("bye status=0")
        check(fe.finish() == 0, "dialog probe exits cleanly")
    finally:
        if fe.proc.poll() is None:
            fe.proc.kill()
            fe.proc.wait()
        if conn is not None:
            conn.close()
        server.close()
        if previous is None:
            os.environ.pop("XDG_RUNTIME_DIR", None)
        else:
            os.environ["XDG_RUNTIME_DIR"] = previous
        shutil.rmtree(run_dir)


def dialog_fake_smoke(runtime, work, jar):
    fe = Frontend(runtime, work, "dialog-fake", ["--input", "cmd:-", jar], data="data-dialog-fake")
    try:
        fe.expect("state running", timeout=90)
        fe.expect("[IME] ANY=", timeout=60)
        wait_frames(fe)
        fe.send("ime dialog on")
        fe.expect("ime dialog on")
        fe.send("tap OK")
        fe.expect("ime edit 1 any - 32")
        fe.send("ime done あ")
        fe.expect("[IME] ANY=3042")
        time.sleep(.25)  # allow the previous tap's key release
        fe.send("tap OK")
        fe.expect("ime edit 2 any - 32")
        fe.send("ime cancel")
        fe.expect("ime completion queued")
        time.sleep(.25)
        fe.send("tap OK")
        fe.expect("ime edit 3 any - 32")
        fe.send("ime done")
        line = fe.expect("[IME] ANY=")
        check(line.endswith("[IME] ANY="), "an empty dialog result clears the field")
        fe.send("ime dialog off")
        fe.expect("ime dialog off")
        fe.send("quit")
        fe.expect("bye status=0")
        check(fe.finish() == 0, "cmd dialog completion and cancellation use the event queue")
    finally:
        if fe.proc.poll() is None:
            fe.proc.kill()
            fe.proc.wait()


def dialog_off_smoke(runtime, work, jar):
    run_dir = tempfile.mkdtemp(prefix="mmdlg-off-")
    path = os.path.join(run_dir, "bananui-input-dialog")
    server = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    server.bind(path)
    server.listen(1)
    server.settimeout(.5)
    previous = os.environ.get("XDG_RUNTIME_DIR")
    os.environ["XDG_RUNTIME_DIR"] = run_dir
    fe = Frontend(runtime, work, "dialog-off", ["--ime", "off", "--input", "cmd:-", jar], data="data-dialog-off")
    try:
        fe.expect("state running", timeout=90)
        fe.expect("[IME] ANY=", timeout=60)
        wait_frames(fe)
        fe.send("tap OK")
        fe.send("tap DIGIT_2")
        fe.expect("[IME] ANY=0061")
        try:
            conn, _ = server.accept()
        except socket.timeout:
            conn = None
        if conn is not None:
            conn.close()
            raise AssertionError("--ime off connected to the dialog socket")
        check(True, "--ime off retains ordinary input and does not connect")
        fe.send("quit")
        fe.expect("bye status=0")
        check(fe.finish() == 0, "--ime off probe exits cleanly")
    finally:
        if fe.proc.poll() is None:
            fe.proc.kill()
            fe.proc.wait()
        server.close()
        if previous is None:
            os.environ.pop("XDG_RUNTIME_DIR", None)
        else:
            os.environ["XDG_RUNTIME_DIR"] = previous
        shutil.rmtree(run_dir)


def all_dialog_smoke(runtime, work, jar):
    dialog_socket = os.path.abspath(jar)
    dialog_fake_smoke(runtime, work, dialog_socket)
    dialog_smoke(runtime, work, dialog_socket)
    dialog_off_smoke(runtime, work, dialog_socket)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--runtime", required=True)
    ap.add_argument("--jar", required=True)
    ap.add_argument("--rms-jar")
    ap.add_argument("--audio-jar")
    ap.add_argument("--ime-jar")
    ap.add_argument("--ime-only", action="store_true")
    ap.add_argument("--work", required=True)
    a = ap.parse_args()

    runtime = os.path.abspath(a.runtime)
    work = os.path.abspath(a.work)
    shutil.rmtree(work, ignore_errors=True)
    os.makedirs(work)
    jar = os.path.abspath(a.jar)
    if a.ime_only:
        if not a.ime_jar:
            raise AssertionError("--ime-only requires --ime-jar")
        all_dialog_smoke(runtime, work, a.ime_jar)
        return

    # 1-4: install, draw, key, lid, END.
    fe = Frontend(runtime, work, "run1", ["--input", "cmd:-", jar])
    fe.expect("installed suite", timeout=60)
    fe.expect("state running")
    wait_frames(fe)
    time.sleep(1.0)
    a1 = fe.snap(os.path.join(work, "1-start.ppm"))
    check(a1[0] == 480 and a1[1] == 854, "snapshot is the panel size")
    check(is_black(row(a1, 0)) and is_black(row(a1, 106)) and is_black(row(a1, 747)),
          "rows outside the 480x640 picture are black")
    check(not is_black(row(a1, 107 + 320)), "the picture is drawn at rows 107..746")

    fe.send("tap DIGIT_5")
    fe.expect("[SIZE] mode=1")
    time.sleep(0.5)
    a2 = fe.snap(os.path.join(work, "2-after-key.ppm"))
    check(a2[2] != a1[2], "DIGIT_5 changed the screen")

    fe.send("lid closed")
    fe.expect("pause requested")
    fe.expect("pause done", timeout=10)
    a3 = fe.snap(os.path.join(work, "3-lid-closed.ppm"))
    check(is_black(a3[2]), "the panel is blank while the lid is closed")
    fe.send("status")
    check("paused=1" in fe.expect("status state="), "the MIDlet reports paused")

    fe.send("lid open")
    fe.expect("resume done", timeout=10)
    time.sleep(0.5)
    a4 = fe.snap(os.path.join(work, "4-lid-open.ppm"))
    check(a4[2] == a2[2], "opening the lid redraws the same picture")

    fe.send("key END down")
    fe.send("key END up")
    fe.expect("exit requested")
    fe.expect("exit done")
    fe.expect("bye")
    check(fe.finish() == 0, "END exits and the frontend quits with status 0")

    # 5: the second start uses the recorded suite.
    fe = Frontend(runtime, work, "run2", ["--input", "cmd:-", jar])
    fe.expect("state running")
    check(not any("installing" in l for l in fe.seen), "no reinstall on the second start")
    fe.send("quit")
    fe.expect("bye")
    check(fe.finish() == 0, "quit stops the VM and exits")

    # 6: a replayed evdev stream through the KYF31 keymap.
    fifo = os.path.join(work, "events")
    os.mkfifo(fifo)
    hold = os.open(fifo, os.O_RDWR)     # keeps the FIFO open between our writes
    fe = Frontend(runtime, work, "run3",
                  ["--input", "cmd:-", "--input", "evdev-replay:" + fifo,
                   "--keymap", os.path.join(runtime, "keymaps", "kyf31.keymap"), jar])
    fe.expect("state running")
    wait_frames(fe)
    time.sleep(0.5)
    sync = input_event(EV_SYN, 0, 0)
    os.write(hold, input_event(EV_KEY, 6, 1) + sync)       # 6 = DIGIT_5 on the KYF31 map
    time.sleep(0.2)
    os.write(hold, input_event(EV_KEY, 6, 0) + sync)
    fe.expect("[SIZE] mode=1")
    check(True, "evdev code 6 reached the MIDlet as DIGIT_5")
    os.write(hold, input_event(EV_KEY, 116, 1) + sync + input_event(EV_KEY, 116, 0) + sync)
    fe.expect("exit done")
    fe.expect("bye")
    os.close(hold)
    check(fe.finish() == 0, "evdev code 116 is END and exits")

    # 7: RMS across restarts.
    if a.rms_jar:
        rms = os.path.abspath(a.rms_jar)
        fe = Frontend(runtime, work, "run4", ["--input", "cmd:-", rms])
        fe.expect("[RMS] NO PREVIOUS STORE", timeout=60)
        fe.send("tap SOFT2")
        line = fe.expect("[RMS] MATCH")
        token = line.split("MATCH close/reopen")[1].split()[0]
        fe.send("key END down")
        fe.send("key END up")
        fe.expect("bye")
        check(fe.finish() == 0, "rms.jar wrote %s" % token)

        fe = Frontend(runtime, work, "run5", ["--input", "cmd:-", rms])
        line = fe.expect("[RMS] PREVIOUS")
        check(token in line, "the record survived a restart")
        fe.send("quit")
        fe.expect("bye")
        fe.finish()

    # 8: audio through the WAV output.
    if a.audio_jar:
        wav = os.path.join(work, "audio.wav")
        fe = Frontend(runtime, work, "run6",
                      ["--input", "cmd:-", "--audio", "wav:" + wav, os.path.abspath(a.audio_jar)])
        fe.expect("audio wav")
        started = time.time()
        # Freeze in the middle of playToEnd. If the synthesiser kept running while frozen,
        # the clip would be over by the thaw and the step would report about its normal
        # length (~5.6 s); frozen properly, it takes that plus the frozen time.
        fe.expect("[audiotest] start -> END_OF_MEDIA", timeout=60)
        time.sleep(1.0)
        fe.send("freeze")
        fe.expect("freeze")
        fe.send("status")
        frames_a = int(fe.expect("status state=").split("frames=")[1].split()[0])
        fe.absent("[audiotest]", 2.5)
        fe.send("status")
        line = fe.expect("status state=")
        frames_b = int(line.split("frames=")[1].split()[0])
        check("frozen=1" in line and frames_a == frames_b,
              "nothing runs while frozen (frames stay at %d)" % frames_a)
        fe.send("thaw")
        fe.expect("thaw after")
        line = fe.expect("[audiotest] OK  start -> END_OF_MEDIA", timeout=30)
        took = int(line.split("(")[1].split("ms")[0])
        check(took >= 7000, "the clip resumed where it stopped (%d ms with 2.5 s frozen)" % took)
        fe.expect("[audiotest] ALL PASS", timeout=120)
        fe.send("quit")
        fe.expect("bye")
        elapsed = time.time() - started
        check(fe.finish() == 0, "audiotest passed every MMAPI check with the WAV output")
        with open(wav, "rb") as f:
            data = f.read()
        rate = struct.unpack("<I", data[24:28])[0]
        samples = struct.unpack("<%dh" % ((len(data) - 44) // 2), data[44:44 + (len(data) - 44) // 2 * 2])
        peak = max(abs(x) for x in samples)
        seconds = len(samples) / float(rate)
        check(peak > 1000, "the WAV holds sound (peak %d)" % peak)
        check(seconds >= elapsed * 0.9, "output ran at the real-time rate (%.1f s of audio)" % seconds)

    # 9: the launcher contract.
    fe = Frontend(runtime, work, "run7", ["--install-only", jar], data="data-launcher")
    fe.expect("hello protocol=1")
    fe.expect("installed suite")
    fe.expect("bye status=0")
    check(fe.finish() == 0, "--install-only installs and exits 0")
    fe = Frontend(runtime, work, "run8", ["--list-suites"], data="data-launcher")
    fe.expect("suite 2\tSize\tmicromidp\t")
    fe.expect("midlet 2\t1\t")
    fe.expect("midlets 2 1")
    fe.expect("suites 1")
    check(fe.finish() == 0, "--list-suites prints suites and their MIDlets")

    fe = Frontend(runtime, work, "run8-midlet", ["--input", "cmd:-", "--suite", "2", "--midlet", "1"],
                  data="data-launcher")
    fe.expect("midlet started")
    fe.expect("state running")
    fe.send("quit")
    fe.expect("bye status=0")
    check(fe.finish() == 0, "--suite and --midlet launch the selected MIDlet")

    # A corrupt suite must not hide valid entries or turn a partial list into success
    # without an explicit diagnostic and the count of the entries that were emitted.
    data_corrupt = "data-corrupt-suite"
    broken_jar = os.path.join(work, "broken-suite.jar")
    copy_with_midlet_name(jar, broken_jar, "BrokenSize")
    fe = Frontend(runtime, work, "run8-corrupt-valid", ["--install-only", jar], data=data_corrupt)
    installed = fe.expect("installed suite")
    valid_id = installed.rsplit(" ", 1)[1]
    fe.expect("bye status=0")
    check(fe.finish() == 0, "a valid suite installs before the corruption check")
    fe = Frontend(runtime, work, "run8-corrupt-broken", ["--install-only", broken_jar], data=data_corrupt)
    installed = fe.expect("installed suite")
    broken_id = installed.rsplit(" ", 1)[1]
    fe.expect("bye status=0")
    check(fe.finish() == 0 and broken_id != valid_id,
          "a second suite with a distinct MIDlet name installs under a different ID")
    property_file = os.path.join(os.path.join(work, data_corrupt), "%08X.ap" % int(broken_id))
    if not os.path.isfile(property_file):
        raise AssertionError("could not find suite %s application properties at %s" % (broken_id, property_file))
    with open(property_file, "wb") as f:
        f.write(b"\x00")
    fe = Frontend(runtime, work, "run8-corrupt-list", ["--list-suites"], data=data_corrupt)
    fe.expect("bye status=0")
    check(fe.finish() == 0, "listing with a corrupt suite still exits successfully")
    check(any("error suite " + broken_id + ": invalid MIDlet list" in line for line in fe.seen),
          "a corrupt suite produces an error diagnostic")
    check(any("suite " + valid_id + "\tSize\t" in line for line in fe.seen),
          "the valid suite is emitted alongside the corruption diagnostic")
    check(any(line.strip() == "[ldev] suites 1" for line in fe.seen),
          "the suite count reflects only the valid row")
    check(not any("suite " + broken_id + "\t" in line for line in fe.seen),
          "a corrupt suite does not produce a partial suite row")
    fe = Frontend(runtime, work, "run8-corrupt-remove", ["--remove-suite", broken_id], data=data_corrupt)
    fe.expect("removed suite " + broken_id)
    fe.expect("bye status=0")
    check(fe.finish() == 0, "a suite with corrupt properties can still be removed by ID")
    fe = Frontend(runtime, work, "run8-corrupt-list-after-remove", ["--list-suites"], data=data_corrupt)
    fe.expect("suite " + valid_id + "\tSize\t")
    fe.expect("suites 1")
    fe.expect("bye status=0")
    check(fe.finish() == 0, "removing the corrupt suite leaves the valid suite listed")

    # A filename index is only a hint. Different JAR bytes with the same basename must not
    # silently launch the old suite: they go to the installer, which updates the same
    # suite (same MIDlet-Name and -Vendor) in place under its ID.
    collision_dir = os.path.join(work, "collision")
    first_dir = os.path.join(collision_dir, "first")
    second_dir = os.path.join(collision_dir, "second")
    os.makedirs(first_dir, exist_ok=True)
    os.makedirs(second_dir, exist_ok=True)
    first_jar = os.path.join(first_dir, "duplicate.jar")
    second_jar = os.path.join(second_dir, "duplicate.jar")
    shutil.copyfile(jar, first_jar)
    shutil.copyfile(jar, second_jar)
    with zipfile.ZipFile(second_jar, "a") as archive:
        archive.writestr("collision-marker.txt", "different content")
    fe = Frontend(runtime, work, "run8-collision-first", ["--install-only", first_jar],
                  data="data-collision")
    installed = fe.expect("installed suite")
    collision_id = installed.rsplit(" ", 1)[1]
    fe.expect("bye status=0")
    check(fe.finish() == 0, "the first JAR with a basename installs")
    fe = Frontend(runtime, work, "run8-collision-second", ["--install-only", second_jar],
                  data="data-collision")
    fe.expect("installed suite " + collision_id)
    fe.expect("bye status=0")
    check(fe.finish() == 0, "a new JAR of the same suite replaces it under the same ID")
    fe = Frontend(runtime, work, "run8-collision-list", ["--list-suites"], data="data-collision")
    fe.expect("suite " + collision_id + "\tSize\t")
    fe.expect("suites 1")
    check(fe.finish() == 0, "the replaced suite is listed once")
    fe = Frontend(runtime, work, "run8-collision-remove", ["--remove-suite", collision_id],
                  data="data-collision")
    fe.expect("removed suite " + collision_id)
    fe.expect("bye status=0")
    check(fe.finish() == 0, "--remove-suite removes by stable ID")

    bad = os.path.join(work, "bad.jar")
    with open(bad, "w") as f:
        f.write("not a zip")
    fe = Frontend(runtime, work, "run9", ["--input", "cmd:-", bad], data="data-bad")
    fe.expect("error install failed")
    check(fe.finish() == 3, "a failed install exits 3 with --on-exit quit")

    fe = Frontend(runtime, work, "run10", ["--input", "cmd:-", "--suite", "2"],
                  data="data-launcher")
    fe.expect("state running")
    wait_frames(fe)
    time.sleep(1.0)
    before = fe.snap(os.path.join(work, "9-before.ppm"))
    # A key held when the launcher takes input over is released to the MIDlet.
    fe.send("key DIGIT_5 down")
    fe.expect("[SIZE] mode=1")
    fe.send("input off")
    fe.expect("input off")
    fe.send("tap DIGIT_5")
    fe.absent("[SIZE] mode=", 1.5)
    check(True, "keys are not delivered while input is off")
    fe.send("display off")
    fe.expect("display off")
    held = fe.snap(os.path.join(work, "9-held.ppm"))
    fe.send("input on")
    fe.expect("input on")
    fe.send("tap DIGIT_5")
    fe.expect("[SIZE] mode=2")
    time.sleep(0.5)
    still = fe.snap(os.path.join(work, "9-still-held.ppm"))
    check(still[2] == held[2], "nothing is drawn while the display is off")
    fe.send("display on")
    fe.expect("display on")
    time.sleep(0.3)
    after = fe.snap(os.path.join(work, "9-after.ppm"))
    check(after[2] != held[2] and not is_black(row(after, 427)),
          "display on draws the MIDlet's current frame")
    fe.send("status")
    check("display=on input=on" in fe.expect("status state="), "status reports display and input")
    fe.send("quit")
    fe.expect("bye status=0")
    check(fe.finish() == 0, "quit exits 0")

    # 10: launching from the manager with OK still held. The manager's VM ends while the
    # key is down, and the release that follows must not reach the finished VM.
    fe = Frontend(runtime, work, "run11", ["--input", "cmd:-"], data="data-launcher")
    fe.expect("launch manager")
    fe.expect("state running")
    wait_frames(fe)
    time.sleep(1.0)
    for _ in range(2):              # Install Application, Manage Certificates, Size
        fe.send("tap DOWN")
        time.sleep(0.3)
    fe.send("key OK down")
    fe.expect("launch 2")
    fe.expect("midlet started")     # the state stays running, so no "state running" here
    fe.expect("[SIZE] mode=0")
    fe.send("key OK up")
    fe.send("status")
    check("suite=2" in fe.expect("status state="),
          "a suite launched from the manager with OK held keeps running")
    fe.send("quit")
    fe.expect("bye status=0")
    check(fe.finish() == 0, "quit exits 0 after a launch from the manager")

    # 11: a crash is reported, and the process still dies by the signal.
    fe = Frontend(runtime, work, "run12", ["--input", "cmd:-", "--suite", "2"],
                  data="data-launcher")
    fe.expect("state running")
    fe.proc.send_signal(signal.SIGSEGV)
    fe.expect("crash signal=11 (SIGSEGV)")
    check(fe.finish() == -signal.SIGSEGV, "a crash notifies and ends by the same signal")
    with open(os.path.join(work, "run12.log")) as f:
        check(" pc=" in f.read(), "the log has the faulting address")

    fe = Frontend(runtime, work, "run13-remove", ["--remove-suite", "2"], data="data-launcher")
    fe.expect("removed suite 2")
    fe.expect("bye status=0")
    check(fe.finish() == 0, "--remove-suite removes the selected test suite")
    fe = Frontend(runtime, work, "run14-empty", ["--list-suites"], data="data-launcher")
    fe.expect("suites 0")
    fe.expect("bye status=0")
    check(fe.finish() == 0, "suite removal leaves an empty, valid list")

    if a.ime_jar:
        all_dialog_smoke(runtime, work, a.ime_jar)
    print("smoke: all checks passed")


if __name__ == "__main__":
    try:
        main()
    except AssertionError as e:
        print("FAIL " + str(e))
        sys.exit(1)
