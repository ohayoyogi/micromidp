/* Input diagnostic: raw Canvas events and UI Commands are separate evidence. */
import javax.microedition.lcdui.*;
import javax.microedition.midlet.MIDlet;

public class TextMIDlet extends MIDlet implements CommandListener {
    private final KeyCanvas keys = new KeyCanvas();
    private final TextBox box = new TextBox("TEXT", "", 32, TextField.ANY);
    private final TextBox numbers = new TextBox("NUMBERS", "", 32, TextField.NUMERIC);
    private final List menu = new List("Input tests", List.IMPLICIT);
    private final Command left = new Command("Left", Command.BACK, 1);
    private final Command right = new Command("Right", Command.SCREEN, 1);
    private final Command back = new Command("Keys", Command.BACK, 1);
    private final Command show = new Command("Show", Command.SCREEN, 1);
    private final Command exit = new Command("Exit", Command.EXIT, 9);
    private boolean initialized;
    private int leftCount, rightCount;

    protected void startApp() {
        if (!initialized) {
            keys.addCommand(left); keys.addCommand(right); keys.setCommandListener(this);
            box.addCommand(back); box.addCommand(show); box.setCommandListener(this);
            numbers.addCommand(back); numbers.addCommand(show); numbers.setCommandListener(this);
            menu.append("Keys", null); menu.append("Text (multi-tap)", null);
            menu.append("Numbers", null); menu.append("Exit", null);
            menu.addCommand(back); menu.addCommand(exit); menu.setCommandListener(this);
            initialized = true;
        }
        Display.getDisplay(this).setCurrent(keys);
    }
    public void commandAction(Command c, Displayable d) {
        if (c == left) { leftCount++; keys.add("CMD Left " + leftCount); }
        else if (c == right) {
            rightCount++; keys.add("CMD Right " + rightCount);
            // A seven-key board has no '#': every second Right opens the same menu.
            if (rightCount % 2 == 0) Display.getDisplay(this).setCurrent(menu);
        }
        else if (c == exit) { notifyDestroyed(); }
        else if (c == back || c == show) {
            if (d == box || d == numbers) {
                String value = ((TextBox)d).getString();
                keys.add("TEXT len=" + value.length());
                // Keep the exact result visible in a scrollable native Form.
                if (c == show) {
                    Form result = new Form("Input result");
                    result.append("length=" + value.length() + "\n[" + value + "]");
                    result.addCommand(back); result.setCommandListener(this);
                    Display.getDisplay(this).setCurrent(result);
                    return;
                }
            }
            Display.getDisplay(this).setCurrent(keys);
        } else if (d == menu && c == List.SELECT_COMMAND) {
            int selected = menu.getSelectedIndex();
            if (selected == 3) notifyDestroyed();
            else if (selected == 1) Display.getDisplay(this).setCurrent(box);
            else if (selected == 2) Display.getDisplay(this).setCurrent(numbers);
            else Display.getDisplay(this).setCurrent(keys);
        }
    }
    protected void pauseApp() { }
    protected void destroyApp(boolean unconditional) { }

    private class KeyCanvas extends Canvas {
        private final String[] log = new String[16];
        private int n, presses, releases, repeats;
        void add(String s) {
            System.out.println("[TEXT] " + s);
            if (n == log.length) { System.arraycopy(log, 1, log, 0, --n); }
            log[n++] = s; repaint();
        }
        protected void keyPressed(int code) {
            presses++; event("P", code);
        }
        protected void keyReleased(int code) {
            releases++; event("R", code);
            if (code == KEY_POUND) Display.getDisplay(TextMIDlet.this).setCurrent(menu);
        }
        protected void keyRepeated(int code) { repeats++; event("H", code); }
        private void event(String kind, int code) {
            int action = 0;
            try { action = getGameAction(code); } catch (IllegalArgumentException ignored) { }
            add(kind + " " + code + " a=" + action);
        }
        protected void sizeChanged(int w, int h) { repaint(); }
        protected void paint(Graphics g) {
            Font f = Font.getFont(Font.FACE_MONOSPACE, Font.STYLE_PLAIN, Font.SIZE_SMALL);
            int line = f.getHeight(), y = 2;
            g.setColor(0x000018); g.fillRect(0, 0, getWidth(), getHeight()); g.setFont(f);
            g.setColor(0xffff80);
            g.drawString("#/Right x2: menu", 2, y, Graphics.TOP|Graphics.LEFT); y += line;
            g.drawString("P=" + presses + " R=" + releases + " H=" + repeats, 2, y, Graphics.TOP|Graphics.LEFT); y += line;
            g.drawString("Left=" + leftCount + " Right=" + rightCount, 2, y, Graphics.TOP|Graphics.LEFT); y += line;
            g.setColor(0xc0ffc0);
            int count = Math.max(0, (getHeight() - y) / line);
            for (int i = Math.max(0, n - count); i < n; i++) {
                g.drawString(log[i], 2, y, Graphics.TOP|Graphics.LEFT); y += line;
            }
        }
    }
}
