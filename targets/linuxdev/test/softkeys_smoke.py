#!/usr/bin/env python3
"""Exercise real MIDP command labels over a fake system-bar socket."""
import os
import socket
import sys
import tempfile
import time
from smoke import Frontend, check, wait_frames


def server_at(path):
    server = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    server.bind(path)
    server.listen(4)
    server.settimeout(60)
    return server


def line_until(inp, expected):
    for _ in range(30):
        line = inp.readline()
        if not line:
            raise AssertionError("softkeys socket closed before %r" % expected)
        if line == expected:
            return
    raise AssertionError("softkeys did not send %r" % expected)


def run(runtime, work, jar, size_jar):
    os.makedirs(work, exist_ok=True)
    directory = tempfile.mkdtemp(prefix="mmsoftkeys-")
    path = os.path.join(directory, "bananui-softkeys")
    old = os.environ.get("XDG_RUNTIME_DIR")
    os.environ["XDG_RUNTIME_DIR"] = directory
    server = conn = None
    fe = None
    try:
        # Install separately so that the server observes the running MIDlet session.
        install = Frontend(runtime, work, "softkeys-install", ["--input", "cmd:-", "--softkeys", "off", "--install-only", jar], data="softkeys-data")
        install.expect("bye status=0", timeout=90)
        check(install.finish() == 0, "softkey probe installed")
        server = server_at(path)
        fe = Frontend(runtime, work, "softkeys", ["--input", "cmd:-", "--app-id", "softkey.probe", jar], data="softkeys-data")
        fe.expect("state running", timeout=90)
        conn, _ = server.accept(); conn.settimeout(40); inp = conn.makefile("rb")
        line_until(inp, b"hello 1 softkey.probe\n")
        line_until(inp, b"labels Back\tMore\t\t\n")
        wait_frames(fe); time.sleep(.5)
        present = fe.snap(os.path.join(work, "softkeys-present.ppm"))
        inp.close(); conn.close(); conn = None; server.close(); server = None; os.unlink(path)
        time.sleep(2)
        absent = fe.snap(os.path.join(work, "softkeys-absent.ppm"))
        check(present[2] != absent[2], "disconnect restores the in-window softkeys")
        server = server_at(path)
        conn, _ = server.accept(); conn.settimeout(40); inp = conn.makefile("rb")
        line_until(inp, b"hello 1 softkey.probe\n")
        line_until(inp, b"labels Back\tMore\t\t\n")
        check(True, "reconnect restores two command labels")
        fe.send("tap SOFT2")
        line_until(inp, b"labels Back\tMenu\t\t\n")
        check(True, "many commands show Menu")
        time.sleep(.4); fe.send("tap SOFT2")
        line_until(inp, b"labels Back\t\t\t\n")
        check(True, "open menu publishes its command")
        fe.send("pause")
        line_until(inp, b"clear\n")
        check(True, "pause clears the system bar")
        fe.expect("pause done")
        fe.send("resume"); fe.expect("resume done")
        for _ in range(30):
            resumed_line = inp.readline()
            if resumed_line.startswith(b"labels ") and resumed_line != b"labels \t\t\t\n":
                break
        else:
            raise AssertionError("resume did not restore labels")
        check(True, "resume restores current command labels")
        fe.send("quit"); fe.expect("bye status=0"); check(fe.finish() == 0, "softkey probe exits")
        fe = None
        inp.close(); conn.close(); conn = None; server.close(); server = None; os.unlink(path)
        # A full-screen Canvas with commands: bar still names them, auto clears them.
        for mode, full in (("bar", b"labels Close\tGo\t\t\n"), ("auto", b"labels \t\t\t\n")):
            server = server_at(path)
            fe = Frontend(runtime, work, "softkeys-full-" + mode, ["--input", "cmd:-", "--softkeys", mode, jar], data="softkeys-data")
            fe.expect("state running", timeout=90)
            conn, _ = server.accept(); conn.settimeout(40); inp = conn.makefile("rb")
            line_until(inp, b"labels Back\tMore\t\t\n")
            wait_frames(fe); time.sleep(.5); fe.send("tap SOFT2"); line_until(inp, b"labels Back\tMenu\t\t\n")
            time.sleep(.4); fe.send("tap SOFT2"); line_until(inp, b"labels Back\t\t\t\n")
            time.sleep(.4); fe.send("tap DIGIT_3"); line_until(inp, full)
            check(True, "%s for a full-screen Canvas with commands: %r" % (mode, full.rstrip(b"\n")))
            if mode == "bar":
                time.sleep(.4); fe.send("tap SOFT2"); line_until(inp, b"labels Close\t\t\t\n")
                check(True, "bar follows a command removed from a full-screen Canvas")
                time.sleep(.4); fe.send("tap SOFT1"); line_until(inp, b"labels Back\tMenu\t\t\n")
                check(True, "the soft keys run the commands of a full-screen Canvas")
            fe.send("quit"); fe.expect("bye status=0"); check(fe.finish() == 0, mode + " full-screen probe exits"); fe = None
            inp.close(); conn.close(); conn = None; server.close(); server = None; os.unlink(path)
        for mode in ("auto", "off"):
            fe = Frontend(runtime, work, "softkeys-" + mode, ["--input", "cmd:-", "--softkeys", mode, jar], data="softkeys-data")
            fe.expect("state running", timeout=90); wait_frames(fe); time.sleep(.5)
            baseline = fe.snap(os.path.join(work, "softkeys-" + mode + ".ppm"))
            check(baseline == absent, "%s startup without a server matches the restored row" % mode)
            fe.send("quit"); fe.expect("bye status=0"); check(fe.finish() == 0, mode + " fallback exits"); fe = None

        # Compare the same untitled Canvas (mode 1) with and without the bar at fit scale.
        install = Frontend(runtime, work, "size-install", ["--input", "cmd:-", "--softkeys", "off", "--install-only", size_jar], data="size-softkeys-data")
        install.expect("bye status=0", timeout=90); check(install.finish() == 0, "geometry probe installed")
        server = server_at(path)
        fe = Frontend(runtime, work, "size-off", ["--input", "cmd:-", "--softkeys", "off", "--display", "sim:500x854", "--scale", "fit", size_jar], data="size-softkeys-data")
        fe.expect("state running", timeout=90)
        fe.expect("[SIZE] mode=0")
        server.settimeout(1)
        try:
            unexpected, _ = server.accept(); unexpected.close()
            raise AssertionError("--softkeys off connected to the server")
        except socket.timeout:
            check(True, "--softkeys off does not connect")
        server.close(); server = None; os.unlink(path)
        wait_frames(fe); fe.send("tap DIGIT_5"); off_size = fe.expect("[SIZE] mode=1")
        time.sleep(.3); fe.send("tap DIGIT_5"); off_full = fe.expect("[SIZE] mode=2")
        fe.send("quit"); fe.expect("bye status=0"); check(fe.finish() == 0, "geometry baseline exits"); fe = None
        def canvas(line):
            w, h = line.split("Canvas=")[1].split()[0].split("x")
            return int(w), int(h)
        # auto: a connected bar shows the labels, but the row keeps its height, so the
        # MIDlet keeps the geometry it would have without a bar.
        server = server_at(path)
        fe = Frontend(runtime, work, "size-auto", ["--input", "cmd:-", "--display", "sim:500x854", "--scale", "fit", size_jar], data="size-softkeys-data")
        fe.expect("state running", timeout=90)
        fe.expect("[SIZE] mode=0")
        conn, _ = server.accept(); conn.settimeout(40); inp = conn.makefile("rb")
        line_until(inp, b"hello 1 micromidp\n"); line_until(inp, b"labels Exit\tNext\t\t\n")
        wait_frames(fe); time.sleep(.3); fe.send("tap DIGIT_5"); auto_size = fe.expect("[SIZE] mode=1")
        check(canvas(auto_size) == canvas(off_size),
              "auto keeps the normal Canvas geometry with a bar: %s" % (canvas(auto_size),))
        time.sleep(.3); fe.send("tap DIGIT_5"); fe.expect("[SIZE] mode=2")
        line_until(inp, b"labels \t\t\t\n")
        check(True, "auto clears the bar for a full-screen Canvas without commands")
        fe.send("quit"); fe.expect("bye status=0"); check(fe.finish() == 0, "auto geometry probe exits"); fe = None
        inp.close(); conn.close(); conn = None; server.close(); server = None; os.unlink(path)
        # bar without a server: the row is still given away (no labels in the window).
        fe = Frontend(runtime, work, "size-bar-alone", ["--input", "cmd:-", "--softkeys", "bar", "--display", "sim:500x854", "--scale", "fit", size_jar], data="size-softkeys-data")
        fe.expect("state running", timeout=90)
        fe.expect("[SIZE] mode=0"); wait_frames(fe); time.sleep(.3)
        fe.send("tap DIGIT_5"); alone_size = fe.expect("[SIZE] mode=1")
        fe.send("quit"); fe.expect("bye status=0"); check(fe.finish() == 0, "bar geometry probe exits"); fe = None
        server = server_at(path)
        fe = Frontend(runtime, work, "size-on", ["--input", "cmd:-", "--softkeys", "bar", "--display", "sim:500x854", "--scale", "fit", size_jar], data="size-softkeys-data")
        fe.expect("state running", timeout=90)
        fe.expect("[SIZE] mode=0")
        conn, _ = server.accept(); conn.settimeout(40); inp = conn.makefile("rb")
        line_until(inp, b"hello 1 micromidp\n"); line_until(inp, b"labels Exit\tNext\t\t\n")
        wait_frames(fe); time.sleep(.3); fe.send("tap DIGIT_5"); on_size = fe.expect("[SIZE] mode=1")
        # --softkeys bar gives the in-window soft key row's height to the Canvas.
        check(canvas(on_size)[0] == canvas(off_size)[0] and canvas(on_size)[1] > canvas(off_size)[1],
              "bar gives the normal Canvas the soft key row: %s -> %s"
              % (canvas(off_size), canvas(on_size)))
        check(canvas(alone_size) == canvas(on_size),
              "bar keeps that Canvas height before the bar connects: %s" % (canvas(alone_size),))
        wait_frames(fe); time.sleep(1)
        fe.send("status"); fe.expect("status state=")  # drain startup notifications
        inp.close(); conn.close(); conn = None; server.close(); server = None; os.unlink(path)
        fe.absent("[SIZE] mode=", 1.5)
        server = server_at(path)
        conn, _ = server.accept(); conn.settimeout(40); inp = conn.makefile("rb")
        line_until(inp, b"hello 1 micromidp\n"); line_until(inp, b"labels Exit\tNext\t\t\n")
        fe.absent("[SIZE] mode=", 1.5)
        check(True, "disconnect and reconnect do not trigger sizeChanged")
        time.sleep(.3); fe.send("tap DIGIT_5"); on_full = fe.expect("[SIZE] mode=2")
        line_until(inp, b"labels \t\t\t\n")
        # Full screen keeps the in-window row while the Canvas has commands; bar gives it away too.
        check(canvas(on_full) == (240, 320) and canvas(off_full)[0] == 240,
              "bar gives a full-screen Canvas the whole screen: %s -> %s"
              % (canvas(off_full), canvas(on_full)))
        fe.send("quit"); fe.expect("bye status=0"); check(fe.finish() == 0, "geometry probe exits"); fe = None
        inp.close(); conn.close(); conn = None; server.close(); server = None; os.unlink(path)

        server = server_at(path)
        fe = Frontend(runtime, work, "softkeys-manager", ["--input", "cmd:-"], data="softkeys-data")
        fe.expect("launch manager"); fe.expect("state running", timeout=90)
        conn, _ = server.accept(); conn.settimeout(40); inp = conn.makefile("rb")
        line_until(inp, b"hello 1 micromidp\n")
        for _ in range(30):
            manager_line = inp.readline()
            if manager_line.startswith(b"labels ") and manager_line != b"labels \t\t\t\n":
                break
        else:
            raise AssertionError("AMS did not publish its commands")
        check(True, "AMS publishes its own commands: %r" % manager_line.rstrip())
        fe.send("quit"); fe.expect("bye status=0"); check(fe.finish() == 0, "AMS exits"); fe = None
        inp.close()
    finally:
        if fe is not None:
            fe.proc.kill(); fe.finish()
        if conn is not None: conn.close()
        if server is not None: server.close()
        if os.path.exists(path): os.unlink(path)
        os.rmdir(directory)
        if old is None: os.environ.pop("XDG_RUNTIME_DIR", None)
        else: os.environ["XDG_RUNTIME_DIR"] = old


if __name__ == "__main__":
    try:
        run(*sys.argv[1:])
    except AssertionError as e:
        print("FAIL " + str(e)); sys.exit(1)
