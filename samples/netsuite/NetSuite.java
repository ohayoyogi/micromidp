/*
 * The rest of what HTTP support needs checked, past "a GET works".
 *
 * NetTest answers "does anything happen at all" and is the one to run first on a new
 * target. This one assumes that much and goes through the matrix: the other methods, the
 * status codes, the two ways a body's length can be expressed, a body that is not text,
 * a header in each direction, a connection nobody is listening for, and enough repeats to
 * show that descriptors come back.
 *
 * WHY IT IS A SECOND MIDlet. Every case here costs a request, and NetTest has to stay
 * short enough to read on a 176x210 screen while it runs. Splitting them keeps the first
 * one usable as a smoke test on hardware and lets this one be as long as it needs to be.
 *
 * EVERY CASE REPORTS PASS OR FAIL WITH THE VALUE THAT DECIDED IT. "FAIL" on its own would
 * mean going back to the source to learn what was expected, and on a board the source is
 * not to hand.
 *
 * THE SERVER'S LOG IS HALF THE EVIDENCE. Cases whose point is that a request ARRIVED --
 * POST's body, the header echo -- are written so the MIDlet can see the answer too, but a
 * request that never left still has to be distinguishable from one that was refused, and
 * only scripts/nettest-server.py can say which.
 */

import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import javax.microedition.io.Connector;
import javax.microedition.io.HttpConnection;
import javax.microedition.lcdui.Canvas;
import javax.microedition.lcdui.Display;
import javax.microedition.lcdui.Font;
import javax.microedition.lcdui.Graphics;
import javax.microedition.midlet.MIDlet;

public class NetSuite extends MIDlet implements Runnable {

    private static final String BASE = "http://127.0.0.1:8080";

    /* Enough repeats that a descriptor leaked per request would exhaust a small rlimit. */
    private static final int REPEATS = 40;

    private final Screen screen = new Screen();
    private int passed;
    private int failed;

    public void startApp() {
        Display.getDisplay(this).setCurrent(screen);
        new Thread(this).start();
    }

    public void pauseApp() { }

    public void destroyApp(boolean unconditional) { }

    public void run() {
        get200();
        head();
        post();
        status(404, "/missing");
        status(500, "/boom");
        chunked();
        binary();
        requestHeader();
        redirect();
        cut();
        refused();
        repeated();

        say("== " + passed + " pass, " + failed + " fail");
        screen.running = false;
        screen.repaint();
        screen.serviceRepaints();
    }

    /* ---------------------------------------------------------------- cases */

    private void get200() {
        HttpConnection c = null;
        try {
            c = open("/hello.txt", HttpConnection.GET);
            int code = c.getResponseCode();
            String body = readAll(c);
            check("get", code == 200 && body.startsWith("hello from nettest"),
                  code + " " + trim(body));
        } catch (Throwable e) {
            fail("get", e);
        } finally {
            close(c);
        }
    }

    /*
     * HEAD must give the headers and no body.
     *
     * Content-Length still describes the body a GET would have returned, so a stack that
     * reads the body anyway would block here waiting for bytes that are never sent. That
     * is the failure this case exists to catch, and it looks like a hang rather than a
     * wrong answer.
     */
    private void head() {
        HttpConnection c = null;
        try {
            c = open("/hello.txt", HttpConnection.HEAD);
            int code = c.getResponseCode();
            long len = c.getLength();
            check("head", code == 200 && len == 19, code + " len=" + len);
        } catch (Throwable e) {
            fail("head", e);
        } finally {
            close(c);
        }
    }

    private void post() {
        HttpConnection c = null;
        OutputStream out = null;
        try {
            c = open("/echo", HttpConnection.POST);
            c.setRequestProperty("Content-Type", "text/plain");
            out = c.openOutputStream();
            out.write("payload".getBytes());
            out.close();
            out = null;
            int code = c.getResponseCode();
            String body = readAll(c);
            check("post", code == 200 && "echo:payload".equals(body.trim()),
                  code + " " + trim(body));
        } catch (Throwable e) {
            fail("post", e);
        } finally {
            if (out != null) {
                try { out.close(); } catch (IOException ignored) { }
            }
            close(c);
        }
    }

    private void status(int expect, String path) {
        HttpConnection c = null;
        try {
            c = open(path, HttpConnection.GET);
            int code = c.getResponseCode();
            check("http" + expect, code == expect, "got " + code);
        } catch (Throwable e) {
            fail("http" + expect, e);
        } finally {
            close(c);
        }
    }

    /*
     * A response with no Content-Length, sent in chunks. MIDP has a separate code path for
     * it and a server that always sends a length never reaches that path.
     */
    private void chunked() {
        HttpConnection c = null;
        try {
            c = open("/chunked", HttpConnection.GET);
            int code = c.getResponseCode();
            String body = readAll(c);
            check("chunked", code == 200 && "first-second-third".equals(body),
                  code + " " + trim(body));
        } catch (Throwable e) {
            fail("chunked", e);
        } finally {
            close(c);
        }
    }

    /*
     * Every byte value 0..255.
     *
     * A path that treats a body as text loses 0x00, or stops at it, or mangles 0x0d0a.
     * Checking the length alone would miss all three, so the bytes are compared.
     */
    private void binary() {
        HttpConnection c = null;
        InputStream in = null;
        try {
            c = open("/binary", HttpConnection.GET);
            in = c.openInputStream();
            byte[] got = readBytes(in);
            boolean ok = (got.length == 256);
            int i;

            for (i = 0; ok && i < 256; i++) {
                if ((got[i] & 0xff) != i) {
                    ok = false;
                }
            }
            check("binary", ok, got.length + "B");
        } catch (Throwable e) {
            fail("binary", e);
        } finally {
            closeStream(in);
            close(c);
        }
    }

    /* A header out and a header back, so setRequestProperty is checked rather than assumed. */
    private void requestHeader() {
        HttpConnection c = null;
        try {
            c = open("/hello.txt", HttpConnection.GET);
            c.setRequestProperty("X-Nettest", "abc");
            int code = c.getResponseCode();
            String seen = c.getHeaderField("X-Nettest-Seen");
            check("header", code == 200 && "abc".equals(seen), "seen=" + seen);
        } catch (Throwable e) {
            fail("header", e);
        } finally {
            close(c);
        }
    }

    /*
     * A 302, which MIDP does NOT follow.
     *
     * That is the specified behaviour, not a gap: HttpConnection hands the status and the
     * Location header to the MIDlet and lets it decide, because following a redirect can
     * cost airtime and can leave the trusted domain. A stack that followed it silently
     * would be the bug. This case pins the behaviour down so that a future change to it
     * cannot pass unnoticed.
     */
    private void redirect() {
        HttpConnection c = null;
        try {
            c = open("/redirect", HttpConnection.GET);
            int code = c.getResponseCode();
            String loc = c.getHeaderField("Location");
            check("redirect", code == 302 && loc != null && loc.endsWith("/hello.txt"),
                  code + " -> " + loc);
        } catch (Throwable e) {
            fail("redirect", e);
        } finally {
            close(c);
        }
    }

    /*
     * A transfer that stops half way.
     *
     * The server promises 1000 bytes, sends ten, and resets the connection. The
     * requirement is an exception or a short read -- ANYTHING BUT A HANG, and anything but
     * reporting a truncated body as complete. A MIDlet on a flaky link meets this often
     * enough that silently returning ten bytes would corrupt whatever it parsed.
     *
     * Either outcome passes, and the report says which, because the two are legitimately
     * different readings of the same event and the point here is that neither is a wait.
     */
    private void cut() {
        HttpConnection c = null;
        InputStream in = null;
        long t = System.currentTimeMillis();
        try {
            c = open("/cut", HttpConnection.GET);
            c.getResponseCode();
            in = c.openInputStream();
            byte[] got = readBytes(in);
            long ms = System.currentTimeMillis() - t;
            check("cut", got.length < 1000, "short read " + got.length + "B " + ms + "ms");
        } catch (IOException e) {
            long ms = System.currentTimeMillis() - t;
            check("cut", true, "threw " + ms + "ms " + e.getClass().getName());
        } catch (Throwable e) {
            fail("cut", e);
        } finally {
            closeStream(in);
            close(c);
        }
    }

    /*
     * A port nobody is listening on.
     *
     * The requirement is an exception rather than a hang: an unreachable server is the
     * normal case in the field, and a MIDlet that freezes on it is worse than one that
     * reports the failure. 9 is the discard port and is not served here.
     */
    private void refused() {
        HttpConnection c = null;
        long t = System.currentTimeMillis();
        try {
            c = (HttpConnection) Connector.open("http://127.0.0.1:9/nothing");
            c.getResponseCode();
            check("refused", false, "no exception");
        } catch (IOException e) {
            long ms = System.currentTimeMillis() - t;
            check("refused", true, ms + "ms " + e.getClass().getName());
        } catch (Throwable e) {
            fail("refused", e);
        } finally {
            close(c);
        }
    }

    /*
     * Enough connections to exhaust a descriptor table if each leaked one.
     *
     * The count that matters is not visible from in here -- it is in /proc/<pid>/fd on the
     * host, which the reproduction in MEASUREMENTS.md reads. This case's job is to make
     * the leak happen if there is one.
     */
    private void repeated() {
        int i;

        for (i = 0; i < REPEATS; i++) {
            HttpConnection c = null;
            try {
                c = open("/hello.txt", HttpConnection.GET);
                if (c.getResponseCode() != 200) {
                    check("repeat", false, "failed at " + i);
                    return;
                }
                readAll(c);
            } catch (Throwable e) {
                fail("repeat@" + i, e);
                return;
            } finally {
                close(c);
            }
        }
        check("repeat", true, REPEATS + "x");
    }

    /* --------------------------------------------------------------- plumbing */

    private HttpConnection open(String path, String method) throws IOException {
        HttpConnection c = (HttpConnection) Connector.open(BASE + path);
        c.setRequestMethod(method);
        return c;
    }

    private static String readAll(HttpConnection c) throws IOException {
        InputStream in = c.openInputStream();
        try {
            return new String(readBytes(in));
        } finally {
            in.close();
        }
    }

    private static byte[] readBytes(InputStream in) throws IOException {
        ByteArrayOutputStream out = new ByteArrayOutputStream();
        byte[] buf = new byte[64];

        for (;;) {
            int n = in.read(buf);
            if (n < 0) {
                break;
            }
            out.write(buf, 0, n);
        }
        return out.toByteArray();
    }

    private static void close(javax.microedition.io.Connection c) {
        if (c != null) {
            try { c.close(); } catch (IOException ignored) { }
        }
    }

    private static void closeStream(InputStream in) {
        if (in != null) {
            try { in.close(); } catch (IOException ignored) { }
        }
    }

    private static String trim(String s) {
        String out = s.replace('\n', ' ').replace('\r', ' ');
        return (out.length() > 24) ? out.substring(0, 24) : out;
    }

    private void check(String name, boolean ok, String detail) {
        if (ok) {
            passed++;
        } else {
            failed++;
        }
        say(pad(name) + (ok ? " PASS " : " FAIL ") + detail);
    }

    private void fail(String name, Throwable e) {
        String msg = e.getMessage();
        failed++;
        say(pad(name) + " FAIL " + e.getClass().getName()
            + (msg == null ? "" : ": " + msg));
    }

    private void say(String line) {
        System.out.println(line);
        screen.add(line);
    }

    private static String pad(String s) {
        StringBuffer b = new StringBuffer(s);
        while (b.length() < 9) {
            b.append(' ');
        }
        return b.toString();
    }

    private class Screen extends Canvas {
        private final String[] lines = new String[14];
        private int count;
        volatile boolean running = true;

        void add(String line) {
            if (count == lines.length) {
                System.arraycopy(lines, 1, lines, 0, lines.length - 1);
                count--;
            }
            lines[count++] = line;
            repaint();
        }

        protected void paint(Graphics g) {
            Font f = Font.getFont(Font.FACE_MONOSPACE, Font.STYLE_PLAIN, Font.SIZE_SMALL);
            int y = 2;
            int i;

            g.setColor(0x000000);
            g.fillRect(0, 0, getWidth(), getHeight());
            g.setFont(f);
            g.setColor(running ? 0xffcc00 : 0x00ff00);
            g.drawString("NETSUITE", 2, y, Graphics.TOP | Graphics.LEFT);
            y += f.getHeight() + 2;

            for (i = 0; i < count; i++) {
                g.setColor(lines[i].indexOf(" FAIL ") >= 0 ? 0xff6666 : 0xffffff);
                g.drawString(lines[i], 2, y, Graphics.TOP | Graphics.LEFT);
                y += f.getHeight();
            }
        }
    }
}
