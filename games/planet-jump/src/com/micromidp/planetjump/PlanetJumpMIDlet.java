/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 ohayoyogi */

package com.micromidp.planetjump;

import javax.microedition.lcdui.Display;
import javax.microedition.midlet.MIDlet;

public final class PlanetJumpMIDlet extends MIDlet {
    private GameCanvas game;

    protected void startApp() {
        if (game == null) game = new GameCanvas(this);
        Display.getDisplay(this).setCurrent(game);
        game.resumeGame();
    }

    protected void pauseApp() {
        if (game != null) game.pauseGame();
    }

    protected void destroyApp(boolean unconditional) {
        if (game != null) game.stopGame();
    }

    void exit() {
        destroyApp(true);
        notifyDestroyed();
    }
}
