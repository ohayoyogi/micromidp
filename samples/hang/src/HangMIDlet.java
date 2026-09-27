/*
 * Stops the VM on purpose, so that the heartbeat can be watched while it is stopped.
 *
 * This is the acceptance test for A-02 and it cannot be written any other way. The claim
 * is "the LED keeps breathing when the VM does not", and the only way to see that is to
 * have a VM that does not. Every other MIDlet in samples/ is careful not to do this.
 *
 * WHAT IT DOES
 *
 *   0-5s     counts down on screen, so it is obvious this is deliberate
 *   then     spins forever inside paint's thread, never returning to MIDP
 *
 * The board must be power-cycled afterwards. That is the point rather than a shortcoming:
 * a hang that could be escaped would not test anything.
 *
 * WHAT TO WATCH
 *
 * The LED. Before A-02 the heartbeat was called from the slice loop, so it stopped exactly
 * when the VM did -- at the one moment anybody needs it, a hung board and a working board
 * looked identical. On core 1 it keeps going, and the stillness of the SCREEN becomes the
 * signal instead.
 *
 * The serial port also stops carrying slice reports, which is the other half: a board
 * whose LED breathes and whose log has gone quiet is a hung VM, and that is a different
 * diagnosis from a board that has gone dark altogether.
 *
 * NOT INSTALLED BY DEFAULT. It is listed in samples/EXCLUDE, because a MIDlet that hangs
 * the machine is not something to leave in an application list by accident. Build with
 * VKVM_CONTENT_INCLUDE=hang.jar to put it on a board.
 */

import javax.microedition.lcdui.Canvas;
import javax.microedition.lcdui.Display;
import javax.microedition.lcdui.Font;
import javax.microedition.lcdui.Graphics;
import javax.microedition.midlet.MIDlet;

public class HangMIDlet extends MIDlet implements Runnable {

    private static final int COUNTDOWN = 5;

    private final Screen screen = new Screen();

    public void startApp() {
        Display.getDisplay(this).setCurrent(screen);
        new Thread(this).start();
    }

    public void pauseApp() { }

    public void destroyApp(boolean unconditional) { }

    public void run() {
        int i;

        for (i = COUNTDOWN; i > 0; i--) {
            screen.left = i;
            screen.repaint();
            try {
                Thread.sleep(1000);
            } catch (InterruptedException ignored) {
            }
        }
        screen.left = 0;
        screen.repaint();
        /*
         * serviceRepaints(), and it is the difference between this screen saying STOPPED and
         * this screen lying.
         *
         * repaint() only REQUESTS a paint; the event thread does it. Every repaint in the
         * countdown above lands because a sleep(1000) follows it and gives that thread its
         * turn. This one has no turn after it -- the next statement never returns -- so the
         * request sits in the queue for ever and the glass keeps showing "stopping in 1".
         *
         * That was the state the first hardware run came back in, and it is the worst
         * possible one for this MIDlet: the board had done exactly what it promised, and
         * the only channel a person without a serial cable can read said it had not got
         * there yet.
         *
         * serviceRepaints() blocks until the pending paint has been serviced, which is the
         * one thing that must happen before this thread stops co-operating.
         */
        screen.serviceRepaints();
        System.out.println("[hang] stopping the VM now. The LED should keep breathing.");

        /*
         * The hang itself.
         *
         * A bare `while (true) {}` is legal Java and a compiler is entitled to assume it
         * has no observable effect; the counter gives it one, so what runs is what was
         * written. Nothing here yields, sleeps or touches MIDP -- the VM simply never gets
         * another timeslice.
         */
        {
            long spins = 0;

            for (;;) {
                spins++;
                if (spins == Long.MAX_VALUE) {
                    System.out.println("unreachable, and it keeps the loop honest");
                }
            }
        }
    }

    private class Screen extends Canvas {
        int left = COUNTDOWN;

        protected void paint(Graphics g) {
            Font f = Font.getFont(Font.FACE_SYSTEM, Font.STYLE_BOLD, Font.SIZE_LARGE);
            int y = 8;

            g.setColor(0x000000);
            g.fillRect(0, 0, getWidth(), getHeight());
            g.setFont(f);
            g.setColor(0xffffff);
            g.drawString("HANG TEST", 4, y, Graphics.TOP | Graphics.LEFT);
            y += f.getHeight() + 6;

            g.setColor(0xffcc00);
            if (left > 0) {
                g.drawString("stopping in " + left, 4, y, Graphics.TOP | Graphics.LEFT);
            } else {
                g.drawString("STOPPED", 4, y, Graphics.TOP | Graphics.LEFT);
            }
            y += f.getHeight() + 10;

            g.setColor(0xaaaaaa);
            g.setFont(Font.getFont(Font.FACE_SYSTEM, Font.STYLE_PLAIN, Font.SIZE_SMALL));
            g.drawString("watch the LED, not", 4, y, Graphics.TOP | Graphics.LEFT);
            y += 14;
            g.drawString("this screen", 4, y, Graphics.TOP | Graphics.LEFT);
            y += 20;
            g.drawString("power-cycle to exit", 4, y, Graphics.TOP | Graphics.LEFT);
        }
    }
}
