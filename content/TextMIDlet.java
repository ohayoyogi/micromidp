/*
 * Does text input work, and if not, which half is broken.
 *
 * MIDP brings its own input methods -- AlphaNumericInputMode and friends are romized into
 * this build -- and they are driven by Canvas.KEY_NUM0..KEY_NUM9, which is exactly what the
 * keypad now delivers. So the expected answer to "how hard is text input" is "it already
 * works", and the cheapest way to find out is to try rather than to reason.
 *
 * TWO SCREENS, BECAUSE "TYPING DOES NOTHING" HAS TWO CAUSES
 *
 * A TextBox that produces no text can mean the keys never arrived, or that they arrived
 * and the input method did nothing with them. From the far side of a serial cable those
 * look identical, and this project has already spent round trips on that exact confusion
 * with the application manager.
 *
 *   KEYS   a Canvas that reports every key code it is given, with the name MIDP has for
 *          it and the game action it maps to. If digits do not appear here, nothing above
 *          this layer can work and the fault is in the keypad or the wiring.
 *
 *   TEXT   a TextBox. If keys appear on the first screen and text does not appear here,
 *          the fault is the input method and nowhere else.
 *
 * The soft keys switch between them, which also exercises the commands the application
 * manager needs -- so a board that cannot reach the second screen has told you something
 * as well.
 */

import javax.microedition.lcdui.Canvas;
import javax.microedition.lcdui.Command;
import javax.microedition.lcdui.CommandListener;
import javax.microedition.lcdui.Display;
import javax.microedition.lcdui.Displayable;
import javax.microedition.lcdui.Font;
import javax.microedition.lcdui.Graphics;
import javax.microedition.lcdui.TextBox;
import javax.microedition.lcdui.TextField;
import javax.microedition.midlet.MIDlet;

public class TextMIDlet extends MIDlet implements CommandListener {

    static final int LINES = 12;

    /* Reports what MIDP handed it, and nothing else. */
    static class KeyCanvas extends Canvas {
        String[] log = new String[LINES];
        int      n = 0;

        void add(String s) {
            System.out.println("[TEXT] " + s);
            if (n == LINES) {
                System.arraycopy(log, 1, log, 0, LINES - 1);
                n--;
            }
            log[n++] = s;
            repaint();
        }

        protected void keyPressed(int keyCode) {
            int action = 0;
            try {
                action = getGameAction(keyCode);
            } catch (Throwable t) {
                /* Some codes have no action; that is an answer, not a failure. */
            }
            add("code=" + keyCode
                    + (keyCode >= 32 && keyCode < 127 ? " '" + (char) keyCode + "'" : "")
                    + " name=" + safeName(keyCode)
                    + " action=" + action);
        }

        private String safeName(int keyCode) {
            try {
                return getKeyName(keyCode);
            } catch (Throwable t) {
                return "?";
            }
        }

        protected void paint(Graphics g) {
            int i, y = 2, lh;

            g.setColor(0x000018);
            g.fillRect(0, 0, getWidth(), getHeight());
            g.setFont(Font.getFont(Font.FACE_MONOSPACE, Font.STYLE_PLAIN, Font.SIZE_SMALL));
            lh = g.getFont().getHeight();
            g.setColor(0xFFFF80);
            g.drawString("KEYS -- press anything", 2, y, Graphics.TOP | Graphics.LEFT);
            y += lh;
            g.setColor(0xC0FFC0);
            for (i = 0; i < n; i++) {
                g.drawString(log[i], 2, y, Graphics.TOP | Graphics.LEFT);
                y += lh;
            }
            if (n == 0) {
                g.setColor(0xFF8080);
                g.drawString("nothing yet", 2, y, Graphics.TOP | Graphics.LEFT);
            }
        }
    }

    private final KeyCanvas keys = new KeyCanvas();
    private final TextBox   box  = new TextBox("TEXT -- type here", "", 64, TextField.ANY);

    private final Command toText = new Command("Text", Command.SCREEN, 1);
    private final Command toKeys = new Command("Keys", Command.SCREEN, 1);
    private final Command show   = new Command("Show", Command.SCREEN, 2);
    private final Command exit   = new Command("Exit", Command.EXIT, 9);

    protected void startApp() {
        keys.addCommand(toText);
        keys.addCommand(exit);
        keys.setCommandListener(this);

        box.addCommand(toKeys);
        box.addCommand(show);
        box.addCommand(exit);
        box.setCommandListener(this);

        System.out.println("[TEXT] start. KEYS screen first; soft key switches to TEXT.");
        Display.getDisplay(this).setCurrent(keys);
    }

    public void commandAction(Command c, Displayable d) {
        if (c == toText) {
            Display.getDisplay(this).setCurrent(box);
        } else if (c == toKeys) {
            Display.getDisplay(this).setCurrent(keys);
        } else if (c == show) {
            /* Printed rather than only drawn: the length matters as much as the content,
             * because an input method that produces nothing and one that produces
             * something invisible look the same on a screen. */
            String s = box.getString();
            System.out.println("[TEXT] contents (" + s.length() + " chars): " + s);
            keys.add("typed " + s.length() + " chars: " + s);
        } else if (c == exit) {
            notifyDestroyed();
        }
    }

    protected void pauseApp() {
    }

    protected void destroyApp(boolean unconditional) {
    }
}
