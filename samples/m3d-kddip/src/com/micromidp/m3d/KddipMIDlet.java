// SPDX-License-Identifier: MIT
package com.micromidp.m3d;

import java.io.IOException;
import javax.microedition.lcdui.Command;
import javax.microedition.lcdui.CommandListener;
import javax.microedition.lcdui.Display;
import javax.microedition.lcdui.Displayable;
import javax.microedition.midlet.MIDlet;
import javax.microedition.midlet.MIDletStateChangeException;

public final class KddipMIDlet extends MIDlet implements CommandListener {
    private KddipCanvas canvas;
    private final Command exit = new Command("Exit", Command.EXIT, 1);
    private final Command change = new Command("Demo / Race", Command.SCREEN, 2);

    protected void startApp() throws MIDletStateChangeException {
        if (canvas == null) {
            try {
                canvas = new KddipCanvas();
            } catch (IOException failure) {
                throw new MIDletStateChangeException("Wren: " + failure.getMessage());
            }
            canvas.addCommand(exit);
            canvas.addCommand(change);
            canvas.setCommandListener(this);
        }
        Display.getDisplay(this).setCurrent(canvas);
        canvas.activate();
    }

    protected void pauseApp() {
        if (canvas != null) canvas.suspendGame();
    }

    protected void destroyApp(boolean unconditional) {
        if (canvas != null) canvas.close();
    }

    public void commandAction(Command command, Displayable source) {
        if (command == exit) {
            destroyApp(true);
            notifyDestroyed();
        } else if (command == change) {
            canvas.toggle();
        }
    }
}
