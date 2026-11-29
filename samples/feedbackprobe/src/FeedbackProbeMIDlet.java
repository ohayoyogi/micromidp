import javax.microedition.midlet.MIDlet;
import javax.microedition.lcdui.*;

/** Exercises MIDP feedback without network, calls or SMS. */
public final class FeedbackProbeMIDlet extends MIDlet implements CommandListener {
    private final Form form = new Form("Feedback probe");
    private final Command vibration = new Command("Vibrate 1s", Command.SCREEN, 1);
    private final Command longVibration = new Command("Vibrate 15s", Command.SCREEN, 2);
    private final Command light = new Command("Flash 3s", Command.SCREEN, 2);
    private final Command stop = new Command("Stop", Command.SCREEN, 3);
    private final Command exit = new Command("Exit", Command.EXIT, 4);
    private final StringItem result = new StringItem("Result", "Select a command");

    public void startApp() {
        if (form.size() == 0) {
            form.append("Check the physical device as well as the return value.");
            form.append(result);
            form.addCommand(vibration);
            form.addCommand(longVibration);
            form.addCommand(light);
            form.addCommand(stop);
            form.addCommand(exit);
            form.setCommandListener(this);
        }
        Display.getDisplay(this).setCurrent(form);
    }
    public void pauseApp() { }
    public void destroyApp(boolean unconditional) { }
    public void commandAction(Command command, Displayable screen) {
        Display display = Display.getDisplay(this);
        if (command == vibration) {
            result.setText("vibrate(1000): " + display.vibrate(1000));
        } else if (command == longVibration) {
            result.setText("vibrate(15000): " + display.vibrate(15000));
        } else if (command == light) {
            result.setText("flashBacklight(3000): " + display.flashBacklight(3000));
        } else if (command == stop) {
            boolean v = display.vibrate(0);
            boolean l = display.flashBacklight(0);
            result.setText("stop: vibration=" + v + " light=" + l);
        } else if (command == exit) {
            notifyDestroyed();
        }
    }
}
