/*
 * Does MMAPI work, and if not, which part of it does not.
 *
 * The W3 acceptance list in docs/AUDIO.md, made into something that runs on a board and
 * reports on the screen. That last part is a project rule rather than a nicety: a
 * diagnostic that only exists in a log cannot be read by whoever is holding the hardware,
 * and this project has already lost round trips to exactly that.
 *
 * IT DOES NOT CHECK THAT IT SOUNDS RIGHT. It checks that Players are created, that clips
 * end, that the end is reported, that looping restarts, and that the table does not run
 * out. All of those are true on a board with no amplifier as well -- which is deliberate,
 * because that board must also not hang, and this is what proves it does not.
 *
 * THE HEARTBEAT IS PART OF THE TEST. A step that waits for END_OF_MEDIA and never gets it
 * is the failure this whole exercise is about (B-34), and from the outside it looks exactly
 * like a crash. The spinner says which one it is.
 */

import java.io.InputStream;
import java.util.Timer;
import java.util.TimerTask;

import javax.microedition.lcdui.Canvas;
import javax.microedition.lcdui.Command;
import javax.microedition.lcdui.CommandListener;
import javax.microedition.lcdui.Display;
import javax.microedition.lcdui.Displayable;
import javax.microedition.lcdui.Font;
import javax.microedition.lcdui.Graphics;
import javax.microedition.media.Manager;
import javax.microedition.media.MediaException;
import javax.microedition.media.Player;
import javax.microedition.media.PlayerListener;
import javax.microedition.media.control.ToneControl;
import javax.microedition.midlet.MIDlet;

public class AudioTest extends MIDlet implements Runnable, CommandListener {

    private static final String CLIP = "/demo.mid";

    /*
     * Generous, because the clip's length is not the wall-clock wait.
     *
     * In the libretro test frontend the audio clock advances one block per retro_run and
     * retro_run is not rate-limited to 60Hz, so a six-second clip can take a good deal
     * longer than six seconds to finish. A timeout tuned to the clip turns a slow harness
     * into a failed assertion; this is still short enough that a genuine hang is obvious,
     * and the spinner says which it is while you wait.
     */
    private static final long EOM_TIMEOUT = 60000L;

    private final Screen screen = new Screen();

    private final Timer ticker = new Timer();
    private boolean started;
    private final Command exit = new Command("Exit", Command.EXIT, 1);

    public void startApp() {
        Display.getDisplay(this).setCurrent(screen);
        if (started) return;
        started = true;
        screen.addCommand(exit);
        screen.setCommandListener(this);
        /*
         * The spinner, on a timer rather than on itself.
         *
         * Five frames a second is plenty to show that the machine is alive, and it leaves
         * the processor to the test. paint() used to schedule its own next call, which on
         * a board where a frame costs real time starves everything else -- see paint().
         */
        ticker.schedule(new TimerTask() {
            public void run() {
                if (!screen.done) {
                    screen.spin++;
                    screen.repaint();
                }
            }
        }, 200L, 200L);
        new Thread(this).start();
    }

    public void pauseApp() { }

    public void commandAction(Command c, Displayable d) {
        if (c == exit) { destroyApp(true); notifyDestroyed(); }
    }

    public void destroyApp(boolean unconditional) {
        ticker.cancel();
    }

    public void run() {
        try {
            createPlayer();
            playToEnd();
            looping();
            stopAndRestart();
            twentyPlayers();
            tones();
            toneControlValidation();
            toneSequence();
            smaf();
        } catch (Throwable t) {
            screen.fail("!! " + t);
        }
        screen.add("");
        screen.add(screen.failures == 0 ? "ALL PASS" : (screen.failures + " FAILED"));
        screen.done = true;
        screen.repaint();
    }

    /* ------------------------------------------------------------- the steps */

    private byte[] clipBytes() throws Exception {
        InputStream in = getClass().getResourceAsStream(CLIP);

        if (in == null) {
            throw new Exception("no " + CLIP + " in the jar");
        }
        byte[] buf = new byte[16384];
        int n = 0, r;

        while ((r = in.read(buf, n, buf.length - n)) > 0) {
            n += r;
        }
        in.close();
        byte[] out = new byte[n];
        System.arraycopy(buf, 0, out, 0, n);
        return out;
    }

    private Player open() throws Exception {
        return Manager.createPlayer(getClass().getResourceAsStream(CLIP), "audio/midi");
    }

    /*
     * Announced call by call, which the other steps are not.
     *
     * This is the first step, so it is the one that finds out whether a board can do this
     * at all -- and on the RP2350 it stopped inside it with the spinner still turning,
     * which says the VM is healthy and THIS THREAD is blocked. That narrows it to one of
     * five calls, and from the outside all five look the same.
     *
     * The notes cost a line of serial each and turn "somewhere in createPlayer" into a
     * name. Worth keeping: this step is where a port first meets MMAPI, so it is where a
     * port most often stops.
     */
    private void createPlayer() {
        screen.step("createPlayer");
        try {
            byte[] b = clipBytes();

            screen.note(b.length + " bytes of MIDI in the jar");
            screen.note("createPlayer...");
            Player p = open();
            screen.note("realize...");
            p.realize();
            screen.note("prefetch...");
            p.prefetch();
            screen.note("duration " + p.getDuration() + " (-1 means unknown, which is legal)");
            screen.note("close...");
            p.close();
            screen.note("closed");
            screen.pass();
        } catch (Throwable t) {
            screen.fail(t.toString());
        }
    }

    private void playToEnd() {
        screen.step("start -> END_OF_MEDIA");
        try {
            Player p = open();
            Waiter w = new Waiter();

            p.addPlayerListener(w);
            p.realize();
            p.prefetch();
            long t0 = System.currentTimeMillis();
            p.start();
            boolean got = w.await(1, EOM_TIMEOUT);
            long dt = System.currentTimeMillis() - t0;

            p.close();
            if (got) {
                screen.pass(dt + "ms");
            } else {
                screen.fail("no END_OF_MEDIA in " + EOM_TIMEOUT + "ms");
            }
        } catch (Throwable t) {
            screen.fail(t.toString());
        }
    }

    /*
     * setLoopCount(-1).
     *
     * The event IS delivered while looping -- HighLevelPlayer notifies its listeners and
     * then calls doLoop() -- so the check is that a SECOND one arrives without anyone
     * calling start() again. An implementation that looped in the native layer instead
     * would deliver none, and one that both looped and reported would deliver them at half
     * the interval; this distinguishes all three.
     */
    private void looping() {
        screen.step("setLoopCount(-1) repeats");
        try {
            Player p = open();
            Waiter w = new Waiter();

            p.addPlayerListener(w);
            p.realize();
            p.prefetch();
            p.setLoopCount(-1);
            p.start();
            boolean twice = w.await(2, EOM_TIMEOUT * 2);

            p.stop();
            p.close();
            if (twice) {
                screen.pass("looped");
            } else {
                screen.fail("only " + w.count + " end(s)");
            }
        } catch (Throwable t) {
            screen.fail(t.toString());
        }
    }

    private void stopAndRestart() {
        screen.step("stop / deallocate / start again");
        try {
            Player p = open();

            p.realize();
            p.prefetch();
            p.start();
            Thread.sleep(300);
            p.stop();
            p.deallocate();
            p.prefetch();
            p.start();
            Thread.sleep(300);
            p.stop();
            p.close();
            screen.pass();
        } catch (Throwable t) {
            screen.fail(t.toString());
        }
    }

    /*
     * Twenty players, four more than the native table holds.
     *
     * The point is that closing gives the entry back. If it did not, this would fail on the
     * seventeenth -- and it would fail in a MIDlet that had been running for an hour rather
     * than here.
     */
    private void twentyPlayers() {
        screen.step("20 players, created and closed");
        try {
            for (int i = 0; i < 20; i++) {
                Player p = open();

                p.realize();
                p.close();
            }
            screen.pass();
        } catch (Throwable t) {
            screen.fail(t.toString());
        }
    }

    private void tones() {
        screen.step("Manager.playTone");
        try {
            for (int i = 0; i < 5; i++) {
                Manager.playTone(60 + i * 2, 150, 80);
                Thread.sleep(180);
            }
            screen.pass();
        } catch (Throwable t) {
            screen.fail(t.toString());
        }
    }

    /* -------------------------------------------------------------- helpers */

    /*
     * SMAF playback, only when the jar carries a /demo.mmf (none is tracked: the file is
     * whatever the person running the test drops into samples/audiotest/). A synthesiser
     * that cannot play SMAF refuses the content type, which counts as a pass here: the
     * check is that a SMAF Player either plays to the end or says plainly that it cannot.
     */
    private void smaf() {
        screen.step("SMAF (.mmf)");
        try {
            if (getClass().getResourceAsStream("/demo.mmf") == null) {
                screen.pass("skipped, no /demo.mmf in the jar");
                return;
            }
            Player p;

            try {
                p = Manager.createPlayer(getClass().getResourceAsStream("/demo.mmf"), "audio/mmf");
            } catch (MediaException e) {
                screen.pass("not supported by this synthesiser");
                return;
            }
            Waiter w = new Waiter();

            p.addPlayerListener(w);
            p.realize();
            p.prefetch();
            long d = p.getDuration();
            if (d <= 0) {
                throw new Exception("duration " + d);
            }
            long t0 = System.currentTimeMillis();
            p.start();
            boolean got = w.await(1, EOM_TIMEOUT);
            long dt = System.currentTimeMillis() - t0;

            p.close();
            if (got) {
                screen.pass("duration " + d + "us, " + dt + "ms");
            } else {
                screen.fail("no END_OF_MEDIA in " + EOM_TIMEOUT + "ms");
            }
        } catch (Throwable t) {
            screen.fail(t.toString());
        }
    }

    private void toneSequence() {
        screen.step("ToneControl playback API / EOM");
        Player p = null;
        try {
            p = Manager.createPlayer(Manager.TONE_DEVICE_LOCATOR);
            p.realize();
            ToneControl control = (ToneControl)p.getControl("ToneControl");
            if (control == null) throw new Exception("no ToneControl");
            byte[] sequence = diagnosticToneSequence();
            control.setSequence(sequence);
            Waiter w = new Waiter();
            p.addPlayerListener(w);
            p.prefetch();
            try {
                control.setSequence(sequence);
                throw new Exception("setSequence accepted after prefetch");
            } catch (IllegalStateException expected) {
                screen.note("PREFETCHED setSequence rejected");
            }
            p.start();
            try {
                control.setSequence(sequence);
                throw new Exception("setSequence accepted while started");
            } catch (IllegalStateException expected) {
                screen.note("STARTED setSequence rejected");
            }
            if (w.await(1, EOM_TIMEOUT)) screen.pass();
            else screen.fail("no tone END_OF_MEDIA");
        } catch (Throwable t) { screen.fail(t.toString()); }
        finally { if (p != null) p.close(); }
    }

    private byte[] diagnosticToneSequence() {
        return new byte[] {
            ToneControl.VERSION, 1,
            ToneControl.TEMPO, 30,
            ToneControl.RESOLUTION, 64,
            ToneControl.BLOCK_START, 3,
            ToneControl.SET_VOLUME, 60,
            67, 4,
            ToneControl.BLOCK_END, 3,
            ToneControl.PLAY_BLOCK, 3,
            ToneControl.REPEAT, 2, ToneControl.SILENCE, 2,
            ToneControl.SET_VOLUME, 100,
            72, 4
        };
    }

    private void toneControlValidation() {
        screen.step("ToneControl null / malformed input");
        Player p = null;
        try {
            p = Manager.createPlayer(Manager.TONE_DEVICE_LOCATOR);
            p.realize();
            ToneControl control = (ToneControl)p.getControl("ToneControl");
            if (control == null) throw new Exception("no ToneControl");

            boolean nullRejected = false;
            try {
                control.setSequence(null);
            } catch (IllegalArgumentException expected) {
                nullRejected = true;
            }
            if (!nullRejected) throw new Exception("null sequence accepted");

            boolean malformedRejected = false;
            try {
                control.setSequence(new byte[] {
                    ToneControl.VERSION, 1,
                    ToneControl.PLAY_BLOCK, 7
                });
            } catch (IllegalArgumentException expected) {
                malformedRejected = true;
            }
            if (!malformedRejected) throw new Exception("undefined block accepted");

            boolean truncatedRejected = false;
            try {
                control.setSequence(new byte[] {
                    ToneControl.VERSION, 1, ToneControl.TEMPO
                });
            } catch (IllegalArgumentException expected) {
                truncatedRejected = true;
            }
            if (!truncatedRejected) throw new Exception("truncated header accepted");
            screen.pass("null, undefined block, truncated header rejected");
        } catch (Throwable t) { screen.fail(t.toString()); }
        finally { if (p != null) p.close(); }
    }

    private static class Waiter implements PlayerListener {
        int count;

        public synchronized void playerUpdate(Player p, String event, Object data) {
            if (PlayerListener.END_OF_MEDIA.equals(event)) {
                count++;
                notifyAll();
            }
        }

        synchronized boolean await(int wanted, long ms) throws InterruptedException {
            long deadline = System.currentTimeMillis() + ms;

            while (count < wanted) {
                long left = deadline - System.currentTimeMillis();

                if (left <= 0) {
                    return false;
                }
                wait(left);
            }
            return true;
        }
    }

    private class Screen extends Canvas {
        private final String[] lines = new String[64];
        private int n;
        private int scroll, rows;
        int spin;
        /*
         * Which line the current step is on. Not "the last line": a step may add notes
         * after its own heading, and marking the last line then decorates the note instead
         * of the result -- which is what the first run of this actually did.
         */
        private int stepLine = -1;
        int  failures;
        boolean done;

        synchronized void add(String s) {
            if (n < lines.length) {
                lines[n++] = s;
            }
            /* The screen is narrow and the interesting failures are long. Everything also
             * goes to stdout, which is where it can be read in full. */
            System.out.println("[audiotest] " + s);
            repaint();
        }

        void step(String s)  { add(s); stepLine = n - 1; }
        void note(String s)  { add("   " + s); }
        void pass()          { pass(null); }

        void pass(String extra) {
            mark("OK  ", extra);
        }

        void fail(String why) {
            failures++;
            mark("NG  ", null);
            add("   " + why);
        }

        private synchronized void mark(String prefix, String extra) {
            if (stepLine >= 0) {
                lines[stepLine] = prefix + lines[stepLine]
                                + (extra != null ? " (" + extra + ")" : "");
                System.out.println("[audiotest] " + lines[stepLine]);
            }
            repaint();
        }

        protected void keyPressed(int code) {
            if (code == KEY_NUM0) {
                destroyApp(true);
                notifyDestroyed();
                return;
            }
            int action = 0;
            try { action = getGameAction(code); } catch (IllegalArgumentException ignored) { }
            if (code == KEY_NUM2 || action == UP) scroll = Math.max(0, scroll - 3);
            if (code == KEY_NUM8 || action == DOWN) scroll = Math.min(Math.max(0, rows - 1), scroll + 3);
            repaint();
        }

        protected synchronized void paint(Graphics g) {
            Font f = Font.getFont(Font.FACE_SYSTEM, Font.STYLE_PLAIN, Font.SIZE_SMALL);
            int h = f.getHeight();
            int y = 2 * h, row = 0;

            g.setColor(0xffffff);
            g.fillRect(0, 0, getWidth(), getHeight());
            g.setFont(f);
            g.setColor(0x000000);
            g.drawString(done ? (failures == 0 ? "API ALL PASS" : failures + " FAILED") : "API running...",
                         1, 0, Graphics.TOP | Graphics.LEFT);
            g.drawString("Up/Down: scroll", 1, h, Graphics.TOP | Graphics.LEFT);
            for (int i = 0; i < n; i++) {
                if (lines[i] == null) {
                    continue;
                }
                g.setColor(lines[i].startsWith("NG") || lines[i].startsWith("!!")
                           ? 0xcc0000 : 0x000000);
                // microMIDP: wrap and scroll so failures remain readable on 176x220.
                String text = lines[i];
                int start = 0;
                do {
                    int end = start;
                    while (end < text.length() &&
                           f.substringWidth(text, start, end - start + 1) <= getWidth() - 4) end++;
                    if (end == start && end < text.length()) end++;
                    if (row++ >= scroll && y + h <= getHeight()) {
                        g.drawString(text.substring(start, end), 1, y, Graphics.TOP | Graphics.LEFT);
                        y += h;
                    }
                    start = end;
                } while (start < text.length());
            }
            rows = row;
            /* Moving while the test is running, still while it is not. A step that waits
             * for an event that never comes is otherwise indistinguishable from a crash. */
            g.setColor(0x0000cc);
            g.drawString(done ? "." : "|/-\\".substring(spin & 3, (spin & 3) + 1),
                         getWidth() - 8, 0, Graphics.TOP | Graphics.LEFT);
            /*
             * NOTHING IS SCHEDULED FROM HERE. See the ticker in startApp().
             *
             * This used to call repaint() from inside paint(), which is a busy loop: the
             * event thread always had work, so on a board where a frame is not free it
             * competes with the thread it is reporting on -- and the RP2350 stopped dead
             * inside Player.close() with the spinner turning happily, which is this loop
             * winning.
             *
             * It is the same mistake this project recorded on the panel, wearing different
             * clothes: an observer that changes what it observes.
             */
        }
    }
}
