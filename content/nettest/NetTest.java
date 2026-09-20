/*
 * What a MIDlet sees when it asks for the network.
 *
 * WHY THIS EXISTS BEFORE ANY NETWORK CODE
 *
 * The javacall socket layer is upstream's stubs on every target, and a stub returns
 * JAVACALL_FAIL. What that turns into by the time it reaches a MIDlet -- an exception, a
 * hang, a silent empty read -- is the thing that has to be known BEFORE anything changes,
 * because otherwise there is nothing to compare a fix against. Run it, keep the output,
 * and run it again afterwards.
 *
 * WHAT IT DOES
 *
 * Four requests in order, each one narrower than the last, so that a failure says which
 * layer gave up rather than just "no network":
 *
 *   1. open      Connector.open("http://...")      -- does the protocol exist at all
 *   2. connect   getResponseCode()                 -- does the socket layer do anything
 *   3. read      read the body                     -- does data come back
 *   4. socket    Connector.open("socket://...")    -- the layer under HTTP, directly
 *
 * Every step reports one of OK / EXC / HANG-ish, with the exception's class and message,
 * and every step is timed. The timing matters: a stub that returns an error immediately
 * and a stub that blocks for ever are the same line of output otherwise, and they need
 * completely different fixes.
 *
 * NO EXTERNAL DEPENDENCY. The host defaults to 127.0.0.1:8080, which is what
 * scripts/nettest-server.py serves. A test that needs the internet is not a test, and on
 * a board with no DNS it fails for the wrong reason. Override with the vkvm.nettest.url
 * system property if a real server is wanted.
 *
 * READ ON THE SCREEN, NOT ONLY IN A LOG. A board has no terminal, so every line goes to
 * both System.out and the canvas. The canvas also carries a spinner: a MIDlet stuck in a
 * blocking connect and a MIDlet that has finished look identical on a still screen, and
 * that difference is the entire point of step 2.
 */

import java.io.DataInputStream;
import java.io.IOException;
import java.io.InputStream;
import java.util.Timer;
import java.util.TimerTask;
import javax.microedition.io.Connector;
import javax.microedition.io.HttpConnection;
import javax.microedition.io.StreamConnection;
import javax.microedition.lcdui.Canvas;
import javax.microedition.lcdui.Display;
import javax.microedition.lcdui.Font;
import javax.microedition.lcdui.Graphics;
import javax.microedition.midlet.MIDlet;

public class NetTest extends MIDlet implements Runnable {

    private static final String DEFAULT_URL = "http://127.0.0.1:8080/hello.txt";

    private final Screen screen = new Screen();
    private String url;

    public void startApp() {
        url = getAppProperty("vkvm.nettest.url");
        if (url == null) {
            url = System.getProperty("vkvm.nettest.url");
        }
        if (url == null) {
            url = DEFAULT_URL;
        }
        Display.getDisplay(this).setCurrent(screen);
        /*
         * The spinner is driven from a Timer, not from the worker.
         *
         * repaint() only happens when somebody asks, and the worker asks only after a step
         * RETURNS. Step 2 is the step that may never return -- which is exactly when the
         * screen has to keep moving. Driven from the worker, the spinner would freeze at
         * the very moment it is needed, and the failure this MIDlet exists to show would
         * look like a finished run.
         */
        new Timer().schedule(new TimerTask() {
            public void run() {
                screen.repaint();
            }
        }, 200L, 200L);
        new Thread(this).start();
    }

    public void pauseApp() { }

    public void destroyApp(boolean unconditional) { }

    public void run() {
        say("[nettest] url = " + url);
        step1Open();
        step2Connect();
        step3Read();
        step4Socket();
        say("[nettest] done");
        screen.running = false;
        screen.repaint();
        screen.serviceRepaints();
    }

    /* 1. Does the http protocol handler exist. */
    private void step1Open() {
        long t = System.currentTimeMillis();
        HttpConnection c = null;
        try {
            c = (HttpConnection) Connector.open(url);
            report("open", t, "OK", null);
        } catch (Throwable e) {
            report("open", t, "EXC", e);
        } finally {
            close(c);
        }
    }

    /*
     * 2. Does anything happen underneath.
     *
     * This is the one that matters. getResponseCode() is where MIDP stops being pure Java
     * and calls the socket protocol, so this is the first line that can reach a javacall
     * stub. Its DURATION is as informative as its result.
     */
    private void step2Connect() {
        long t = System.currentTimeMillis();
        HttpConnection c = null;
        try {
            c = (HttpConnection) Connector.open(url);
            int code = c.getResponseCode();
            report("connect", t, "OK http " + code, null);
        } catch (Throwable e) {
            report("connect", t, "EXC", e);
        } finally {
            close(c);
        }
    }

    /* 3. Does a body come back. */
    private void step3Read() {
        long t = System.currentTimeMillis();
        HttpConnection c = null;
        InputStream in = null;
        try {
            c = (HttpConnection) Connector.open(url);
            in = c.openInputStream();
            byte[] buf = new byte[64];
            int n = new DataInputStream(in).read(buf);
            String body = (n > 0) ? new String(buf, 0, n) : "";
            report("read", t, "OK " + n + "B " + trim(body), null);
        } catch (Throwable e) {
            report("read", t, "EXC", e);
        } finally {
            if (in != null) {
                try { in.close(); } catch (IOException ignored) { }
            }
            close(c);
        }
    }

    /*
     * 4. The layer under HTTP, on its own.
     *
     * MIDP's http is pure Java over protocol/socket, so a failure in the steps above could
     * belong to either. Asking for a raw socket separates them: if this fails the same way,
     * the fault is below http and the 28 javacall_socket_ / javacall_network_ entry points
     * are the place to look.
     */
    private void step4Socket() {
        long t = System.currentTimeMillis();
        StreamConnection c = null;
        try {
            c = (StreamConnection) Connector.open(hostPortOf(url));
            report("socket", t, "OK", null);
        } catch (Throwable e) {
            report("socket", t, "EXC", e);
        } finally {
            close(c);
        }
    }

    /* "http://host:port/path" -> "socket://host:port". Deliberately not a URL parser. */
    private static String hostPortOf(String u) {
        int start = u.indexOf("//");
        if (start < 0) {
            return "socket://127.0.0.1:8080";
        }
        start += 2;
        int end = u.indexOf('/', start);
        String hostPort = (end < 0) ? u.substring(start) : u.substring(start, end);
        if (hostPort.indexOf(':') < 0) {
            hostPort = hostPort + ":80";
        }
        return "socket://" + hostPort;
    }

    private void report(String step, long startedAt, String result, Throwable e) {
        long ms = System.currentTimeMillis() - startedAt;
        String line = pad(step) + " " + pad6(ms + "ms") + " " + result;
        if (e != null) {
            String msg = e.getMessage();
            line = line + " " + e.getClass().getName() + (msg == null ? "" : ": " + msg);
        }
        say(line);
    }

    private void say(String line) {
        System.out.println(line);
        screen.add(line);
    }

    private static void close(javax.microedition.io.Connection c) {
        if (c != null) {
            try { c.close(); } catch (IOException ignored) { }
        }
    }

    private static String trim(String s) {
        String out = s.replace('\n', ' ').replace('\r', ' ');
        return (out.length() > 20) ? out.substring(0, 20) : out;
    }

    private static String pad(String s) {
        StringBuffer b = new StringBuffer(s);
        while (b.length() < 8) {
            b.append(' ');
        }
        return b.toString();
    }

    private static String pad6(String s) {
        StringBuffer b = new StringBuffer();
        while (b.length() + s.length() < 6) {
            b.append(' ');
        }
        return b.append(s).toString();
    }

    private class Screen extends Canvas {
        private final String[] lines = new String[12];
        private int count;
        volatile boolean running = true;
        private int tick;

        void add(String line) {
            if (count < lines.length) {
                lines[count++] = line;
            }
            repaint();
        }

        protected void paint(Graphics g) {
            Font f = Font.getFont(Font.FACE_MONOSPACE, Font.STYLE_PLAIN, Font.SIZE_SMALL);
            int y = 2;
            int i;

            g.setColor(0x000000);
            g.fillRect(0, 0, getWidth(), getHeight());
            g.setFont(f);

            g.setColor(0xffcc00);
            g.drawString("NETTEST", 2, y, Graphics.TOP | Graphics.LEFT);

            /*
             * The spinner. Step 2 can block for ever inside a stub, and a frozen MIDlet and
             * a finished one are the same still screen without this.
             */
            if (running) {
                tick++;
                g.drawString("|/-\\".substring(tick & 3, (tick & 3) + 1),
                             getWidth() - 10, y, Graphics.TOP | Graphics.LEFT);
            } else {
                g.drawString(".", getWidth() - 10, y, Graphics.TOP | Graphics.LEFT);
            }
            y += f.getHeight() + 2;

            g.setColor(0xffffff);
            for (i = 0; i < count; i++) {
                g.drawString(lines[i], 2, y, Graphics.TOP | Graphics.LEFT);
                y += f.getHeight();
            }
        }
    }
}
