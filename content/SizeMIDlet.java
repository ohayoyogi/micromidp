/* Geometry probe: keep each card visible until the operator advances it. */
import javax.microedition.lcdui.*;
import javax.microedition.midlet.MIDlet;

public class SizeMIDlet extends MIDlet implements CommandListener {
    private final Command next = new Command("Next", Command.SCREEN, 1);
    private final Command exit = new Command("Exit", Command.EXIT, 1);
    private Probe probe;
    private int mode;
    protected void startApp() { if (probe == null) showMode(); }
    private void showMode() {
        probe = new Probe();
        probe.setTitle(mode == 0 ? "Titled Canvas" : null);
        probe.setFullScreenMode(mode == 2);
        if (mode != 2) { probe.addCommand(next); probe.addCommand(exit); probe.setCommandListener(this); }
        Display.getDisplay(this).setCurrent(probe);
    }
    public void commandAction(Command c, Displayable d) {
        if (c == exit) notifyDestroyed();
        else if (c == next) { mode = (mode + 1) % 3; showMode(); }
    }
    protected void pauseApp() { }
    protected void destroyApp(boolean unconditional) { }
    private class Probe extends Canvas {
        protected void keyPressed(int code) {
            int action = 0;
            try { action = getGameAction(code); } catch (IllegalArgumentException ignored) { }
            if (code == KEY_NUM0) notifyDestroyed();
            else if (code == KEY_NUM5 || action == FIRE) {
                mode = (mode + 1) % 3; showMode();
            }
        }
        protected void sizeChanged(int w, int h) {
            System.out.println("[SIZE] mode=" + mode + " Canvas=" + w + "x" + h);
            repaint();
        }
        protected void paint(Graphics g) {
            int w = getWidth(), h = getHeight();
            Font f = Font.getFont(Font.FACE_SYSTEM, Font.STYLE_PLAIN, Font.SIZE_SMALL);
            int line = f.getHeight();
            g.setColor(0x102030); g.fillRect(0, 0, w, h);
            g.setColor(0xffffff); g.drawRect(0, 0, w - 1, h - 1); g.setFont(f);
            g.drawString(mode == 0 ? "Titled" : mode == 1 ? "No title" : "Fullscreen", 3, 3, Graphics.TOP|Graphics.LEFT);
            g.drawString("Canvas " + w + "x" + h, 3, 3 + line, Graphics.TOP|Graphics.LEFT);
            g.drawString("5/Fire next; 0 exit", 3, 3 + 2 * line, Graphics.TOP|Graphics.LEFT);
            int top = 6 + 3 * line, bar = (w - 8) / 3;
            int[] colors = {0xff0000, 0x00ff00, 0x0000ff};
            String[] labels = {"R", "G", "B"};
            for (int i = 0; i < 3; i++) {
                g.setColor(colors[i]); g.fillRect(3 + i * bar, top, bar, line + 4);
                g.setColor(i == 2 ? 0xffffff : 0x000000);
                g.drawString(labels[i], 5 + i * bar, top + 2, Graphics.TOP|Graphics.LEFT);
            }
            top += line + 8;
            int side = Math.min(64, Math.min(w - 8, h - top - 4));
            if (side > 0) {
                int x = (w - side) / 2;
                g.setColor(0xffff80); g.drawRect(x, top, side, side);
                g.drawArc(x, top, side, side, 0, 360);
            }
        }
    }
}
