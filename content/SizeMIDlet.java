/*
 * How much of the screen does a MIDlet actually get?
 *
 * The question this answers is not "what resolution is the device" -- javacall already
 * says that -- but how much of it survives MIDP's own furniture. A Canvas is handed what
 * is left after the title bar and the soft key labels, and the difference is large enough
 * to matter: on the sizes this project runs, it is a fifth of the height.
 *
 * The numbers are not guessable from the skin file either. TITLE_HEIGHT and
 * SOFTBTN_HEIGHT are in there as constants, but Chameleon lays out from the FONT as well,
 * a title is only reserved when there is one, and a Form is not a Canvas. So this prints
 * what each kind of screen was really given, on the build in front of you.
 *
 * Printed rather than drawn, deliberately: the interesting comparison is between four
 * numbers that cannot all be on screen at once -- and one of them is the size of the
 * screen they would have to fit on.
 */

import javax.microedition.lcdui.Canvas;
import javax.microedition.lcdui.Display;
import javax.microedition.lcdui.Font;
import javax.microedition.lcdui.Form;
import javax.microedition.lcdui.Graphics;
import javax.microedition.midlet.MIDlet;

public class SizeMIDlet extends MIDlet {

    static class Probe extends Canvas {
        Probe(boolean full, String title) {
            setFullScreenMode(full);
            setTitle(title);           /* null means "no title bar at all" */
        }

        protected void paint(Graphics g) {
            g.setColor(0x102030);
            g.fillRect(0, 0, getWidth(), getHeight());
        }
    }

    private void report(String what, Canvas c) {
        Display.getDisplay(this).setCurrent(c);
        /* setCurrent is asynchronous: the size is not final until the screen has actually
         * been shown, and asking too early returns the size it had before. */
        try {
            Thread.sleep(300);
        } catch (InterruptedException e) {
        }
        System.out.println("[SIZE] " + what + " = " + c.getWidth() + "x" + c.getHeight());
    }

    protected void startApp() {
        Font f = Font.getDefaultFont();

        System.out.println("[SIZE] --- what MIDP gives a MIDlet on this build ---");

        report("Canvas, titled     ", new Probe(false, "Title"));
        report("Canvas, no title   ", new Probe(false, null));
        report("Canvas, fullscreen ", new Probe(true, "Title"));

        Form form = new Form("Title");
        Display.getDisplay(this).setCurrent(form);
        try {
            Thread.sleep(300);
        } catch (InterruptedException e) {
        }
        System.out.println("[SIZE] Form               = "
                + form.getWidth() + "x" + form.getHeight());

        /* The font is half the reason the bars are the height they are, so it belongs in
         * the same report rather than in a second run. */
        System.out.println("[SIZE] default font: height " + f.getHeight()
                + ", baseline " + f.getBaselinePosition()
                + ", 'M' " + f.charWidth('M'));
        System.out.println("[SIZE] small font:   height "
                + Font.getFont(Font.FACE_SYSTEM, Font.STYLE_PLAIN, Font.SIZE_SMALL).getHeight());
        System.out.println("[SIZE] large font:   height "
                + Font.getFont(Font.FACE_SYSTEM, Font.STYLE_PLAIN, Font.SIZE_LARGE).getHeight());
        System.out.println("[SIZE] done");
    }

    protected void pauseApp() {
    }

    protected void destroyApp(boolean unconditional) {
    }
}
