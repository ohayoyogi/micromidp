/* Diagnostic for text-entry dialogs and the ordinary MIDP input modes. */
import javax.microedition.lcdui.Command;
import javax.microedition.lcdui.CommandListener;
import javax.microedition.lcdui.Display;
import javax.microedition.lcdui.Displayable;
import javax.microedition.lcdui.Form;
import javax.microedition.lcdui.Item;
import javax.microedition.lcdui.ItemStateListener;
import javax.microedition.lcdui.TextBox;
import javax.microedition.lcdui.TextField;
import javax.microedition.midlet.MIDlet;

public final class ImeProbeMIDlet extends MIDlet implements CommandListener, ItemStateListener, Runnable {
    private final Form form = new Form("Input probe");
    private final TextField any = new TextField("ANY", "", 32, TextField.ANY);
    private final TextField number = new TextField("NUMERIC", "12", 8, TextField.NUMERIC);
    private final TextField password = new TextField("PASSWORD", "", 32, TextField.ANY | TextField.PASSWORD);
    private final TextBox box = new TextBox("TextBox", "", 32, TextField.ANY);
    // microMIDP: BACK gets a direct soft key even when input modes add a menu.
    private final Command open = new Command("TextBox", Command.BACK, 1);
    private final Command back = new Command("Back", Command.BACK, 1);
    private final Command exit = new Command("Exit", Command.EXIT, 2);
    private volatile boolean stopped;
    private boolean initialized;
    private String lastBox = "";

    protected void startApp() {
        if (!initialized) {
            any.setInitialInputMode("MIDP_LOWERCASE_LATIN");
            box.setInitialInputMode("MIDP_LOWERCASE_LATIN");
            form.append(any); form.append(number); form.append(password);
            form.addCommand(open); form.addCommand(exit);
            form.setCommandListener(this); form.setItemStateListener(this);
            box.addCommand(back); box.setCommandListener(this);
            initialized = true;
            new Thread(this).start();
        }
        Display.getDisplay(this).setCurrent(form);
        printAll();
    }
    private synchronized void print(String name, String text) {
        StringBuffer out = new StringBuffer();
        for (int i = 0; i < text.length(); i++) {
            if (i != 0) out.append(',');
            String hex = Integer.toHexString(text.charAt(i));
            for (int j = hex.length(); j < 4; j++) out.append('0');
            out.append(hex);
        }
        System.out.println("[IME] " + name + "=" + out);
    }
    private synchronized void printAll() {
        print("ANY", any.getString()); print("NUMERIC", number.getString());
        print("PASSWORD", password.getString()); print("TextBox", box.getString());
    }
    public void itemStateChanged(Item item) {
        printAll();
    }
    public void commandAction(Command command, Displayable displayable) {
        if (command == open) Display.getDisplay(this).setCurrent(box);
        else if (command == back) Display.getDisplay(this).setCurrent(form);
        else if (command == exit) { stopped = true; notifyDestroyed(); }
    }
    public void run() {
        while (!stopped) {
            String value = box.getString();
            if (!value.equals(lastBox)) { lastBox = value; printAll(); }
            try { Thread.sleep(100); } catch (InterruptedException ignored) { }
        }
    }
    protected void pauseApp() { }
    protected void destroyApp(boolean unconditional) { stopped = true; }
}
