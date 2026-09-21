import javax.microedition.lcdui.Canvas;
import javax.microedition.lcdui.Display;
import javax.microedition.lcdui.Graphics;
import javax.microedition.midlet.MIDlet;

/** Small build/smoke-test application for the development container. */
public final class HelloMIDlet extends MIDlet {
    private final Canvas canvas = new HelloCanvas();

    protected void startApp() {
        Display.getDisplay(this).setCurrent(canvas);
    }

    protected void pauseApp() {
    }

    protected void destroyApp(boolean unconditional) {
    }

    private final class HelloCanvas extends Canvas {
        private String keyMessage = "Key: none";

        protected void paint(Graphics g) {
            g.setColor(0x102040);
            g.fillRect(0, 0, getWidth(), getHeight());
            g.setColor(0xffffff);
            // Keep a real branch in the smoke test. Besides exercising the small-screen
            // case, this makes preverify emit a StackMap, so midletc can prove that the
            // generated jar passed through the preverifier rather than plain javac.
            String message = getWidth() < 128 ? "Hello!" : "Hello, MIDP!";
            g.drawString(message, getWidth() / 2, getHeight() / 2,
                         Graphics.HCENTER | Graphics.BASELINE);
            g.drawString(keyMessage, getWidth() / 2, getHeight() / 2 + 24,
                         Graphics.HCENTER | Graphics.BASELINE);
        }

        protected void keyPressed(int keyCode) {
            String keyName = getKeyName(keyCode);
            keyMessage = "Key: " + keyName;
            System.out.println("KEY_PRESSED code=" + keyCode + " name=" + keyName);
            repaint();

            // The Windows smoke test uses 0 as its explicit, observable exit action.
            if (keyCode == KEY_NUM0) {
                HelloMIDlet.this.notifyDestroyed();
            }
        }

        protected void keyReleased(int keyCode) {
            System.out.println("KEY_RELEASED code=" + keyCode);
        }

        protected void keyRepeated(int keyCode) {
            System.out.println("KEY_REPEATED code=" + keyCode);
        }
    }
}
