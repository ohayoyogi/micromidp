// SPDX-License-Identifier: MIT
package com.micromidp.m3d;

import java.io.IOException;
import javax.microedition.lcdui.Canvas;
import javax.microedition.lcdui.Graphics;

/** MIDP shell only. Animation and game code do not depend on Java SE. */
final class KddipCanvas extends Canvas implements Runnable {
    private final WrenKddip viewer;
    private final Circuit circuit = new Circuit();
    private MIDletRaceRenderer raceView;
    private boolean race;
    private int previous, targetW, targetH;
    private final Object game = new Object();
    private boolean active, visible, closed;
    private int held, pressed;
    private Thread worker;

    KddipCanvas() throws IOException {
        setFullScreenMode(true);
        viewer = new WrenKddip();
    }

    synchronized void activate() {
        if (closed) return;
        active = true;
        if (worker == null) {
            worker = new Thread(this);
            worker.start();
        }
        notifyAll();
    }

    synchronized void suspendGame() {
        active = false;
        held = pressed = 0;
    }

    synchronized void close() {
        closed = true;
        notifyAll();
    }

    protected synchronized void showNotify() { visible = true; notifyAll(); }
    protected synchronized void hideNotify() { visible = false; held = pressed = 0; }
    synchronized void toggle() { pressed |= Scene.HASH; }

    private int key(int keyCode) {
        switch (keyCode) {
            case KEY_NUM2: return Scene.UP;
            case KEY_NUM8: return Scene.DOWN;
            case KEY_NUM4: return Scene.LEFT;
            case KEY_NUM6: return Scene.RIGHT;
            case KEY_NUM5: return Scene.FIRE;
            case KEY_STAR: return Scene.STAR;
            case KEY_POUND: return Scene.HASH;
            case KEY_NUM0: return Scene.RESET;
        }
        int action;
        try { action = getGameAction(keyCode); }
        catch (IllegalArgumentException unknown) { return 0; }
        switch (action) {
            case UP: return Scene.UP;
            case DOWN: return Scene.DOWN;
            case LEFT: return Scene.LEFT;
            case RIGHT: return Scene.RIGHT;
            case FIRE: return Scene.FIRE;
            case GAME_A: return Scene.HASH;
            case GAME_B: return Scene.STAR;
        }
        return 0;
    }

    protected synchronized void keyPressed(int code) {
        int k = key(code);
        pressed |= k;
        held |= k;
    }

    protected synchronized void keyReleased(int code) { held &= ~key(code); }

    public void run() {
        long last = System.currentTimeMillis();
        int debt = 1000; // thousandths of one 30 Hz simulation step
        while (true) {
            synchronized (this) {
                while (!closed && (!active || !visible)) {
                    try { wait(); } catch (InterruptedException interrupted) { return; }
                    last = System.currentTimeMillis();
                    debt = 1000;
                }
                if (closed) return;
            }
            long now = System.currentTimeMillis();
            long elapsed = now - last;
            last = now;
            if (elapsed > 0) debt += (int) Math.min(elapsed, 400L) * 30;
            int steps = debt / 1000;
            if (steps > 0) {
                debt %= 1000;
                int keys, edge;
                synchronized (this) {
                    keys = held;
                    edge = pressed;
                    pressed = 0;
                }
                // Simulate time missed during a slow interpreted repaint.
                // One input edge and at most one repaint per batch.
                synchronized (game) {
                    advance(keys | edge);
                    for (int i = 1; i < steps; i++) advance(keys);
                }
                repaint();
            }
            try { Thread.sleep(Math.max(1, (1030 - debt) / 30)); }
            catch (InterruptedException interrupted) { return; }
        }
    }

    private void advance(int mask) {
        int edge = mask & ~previous;
        previous = mask;
        if ((edge & Scene.HASH) != 0) {
            race = !race;
            return;
        }
        if (race) circuit.step(mask, edge);
        else viewer.step(mask, edge);
    }

    protected void paint(Graphics g) {
        int w = getWidth(), h = getHeight();
        if (w < 1 || h < 1) return;
        synchronized (game) {
            if (!race) {
                viewer.paint(g, w, h);
            } else {
                if (raceView == null || targetW != w || targetH != h) {
                    raceView = new MIDletRaceRenderer(w, h);
                    targetW = w; targetH = h;
                }
                raceView.paint(g, circuit);
            }
        }
    }
}
