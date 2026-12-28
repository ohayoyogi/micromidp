import javax.microedition.midlet.MIDlet;
import javax.microedition.lcdui.*;

/** Exercises commands and menus without making calls or using the network. */
public final class SoftkeyProbeMIDlet extends MIDlet implements CommandListener {
    private final Form form = new Form("Softkey probe");
    private final Command back = new Command("Back", Command.BACK, 1);
    private final Command more = new Command("More", Command.SCREEN, 1);
    private final Command extra = new Command("Extra", Command.SCREEN, 2);
    private final Command third = new Command("Third", Command.SCREEN, 3);
    private final Command close = new Command("Close", Command.BACK, 1);
    private final Command go = new Command("Go", Command.SCREEN, 1);
    /** Third shows a full-screen Canvas with commands; Go removes itself. */
    private final Canvas full = new Canvas() {
        protected void paint(Graphics g) {
            g.setColor(0x204060); g.fillRect(0, 0, getWidth(), getHeight());
        }
    };
    public void startApp() {
        form.append("Select More to add commands.");
        form.addCommand(back); form.addCommand(more); form.setCommandListener(this);
        Display.getDisplay(this).setCurrent(form);
    }
    public void pauseApp() { }
    public void destroyApp(boolean unconditional) { }
    public void commandAction(Command command, Displayable display) {
        if (command == more) { form.addCommand(extra); form.addCommand(third); }
        if (command == third) {
            full.setFullScreenMode(true);
            full.addCommand(close); full.addCommand(go); full.setCommandListener(this);
            Display.getDisplay(this).setCurrent(full);
        }
        if (command == go) full.removeCommand(go);
        if (command == close) Display.getDisplay(this).setCurrent(form);
        if (command == back) notifyDestroyed();
    }
}
