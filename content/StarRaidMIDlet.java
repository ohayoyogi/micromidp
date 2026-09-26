/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 ohayoyogi */

import javax.microedition.lcdui.Display;
import javax.microedition.lcdui.Graphics;
import javax.microedition.lcdui.game.GameCanvas;
import javax.microedition.media.Manager;
import javax.microedition.midlet.MIDlet;

/**
 * STAR RAID -- a demonstration that this is a game machine, not a test harness.
 *
 * Deliberately an action game. The MIDlets before it drew a still picture and asked a
 * person to judge it; nothing in that exercises the parts a game leans on -- a frame
 * arriving on time, input read every frame rather than as events, dozens of moving things
 * hitting each other, and audio calls that must not throw when there is no audio. This one
 * only works if all of those hold, and it stops being fun before it stops working, which
 * makes it a more sensitive instrument than a pass/fail card.
 *
 * Written for an interpreter with no JIT. That is why:
 *   - entities are parallel int arrays, not objects. No allocation in the loop, so the
 *     collector has nothing to do while the game runs and cannot pause it.
 *   - collision is a rectangle overlap on ints. No square roots, no floats anywhere.
 *   - motion uses 8.8 fixed point. Floats on a machine like this are a software library.
 *   - the whole frame is drawn with fillRect, fillTriangle and drawLine, which measured
 *     at 315, and 124 frames per second on hardware. Text is the slow one at 113, so the
 *     HUD is short.
 */
public class StarRaidMIDlet extends MIDlet {

    private Canvas canvas;

    protected void startApp() {
        if (canvas == null) {
            canvas = new Canvas(this);
            Display.getDisplay(this).setCurrent(canvas);
            canvas.start();
        } else {
            canvas.resume();
        }
    }

    protected void pauseApp() {
        if (canvas != null) {
            canvas.pause();
        }
    }

    protected void destroyApp(boolean unconditional) {
        if (canvas != null) {
            canvas.stop();
        }
    }

    void quit() {
        destroyApp(true);
        notifyDestroyed();
    }

    /** The game. One class, because CLDC class loading is not free. */
    static final class Canvas extends GameCanvas implements Runnable {

        /* ---- tuning ------------------------------------------------------------- */

        private static final int FRAME_MS   = 40;      /* 25 fps asked for */
        private static final int FP         = 8;       /* fixed point shift */

        private static final int MAX_SHOTS  = 12;
        private static final int MAX_FOES   = 18;
        private static final int MAX_FLAK   = 24;      /* enemy fire */
        private static final int MAX_BITS   = 48;      /* explosion particles */
        private static final int MAX_STARS  = 36;

        private static final int STATE_TITLE = 0;
        private static final int STATE_PLAY  = 1;
        private static final int STATE_DEAD  = 2;
        private static final int STATE_OVER  = 3;

        /* ---- state -------------------------------------------------------------- */

        private final StarRaidMIDlet owner;
        private volatile boolean running;
        private volatile boolean paused;
        private Thread thread;

        private int w, h;
        private int state;
        private int stateTimer;

        private int shipX, shipY;          /* fixed point */
        private int lives, score, wave, waveLeft, spawnTimer, invuln, cooldown;
        private int best;

        /* Entities. Parallel arrays: x, y, dx, dy in fixed point; kind/life as ints. */
        private final int[] shotX = new int[MAX_SHOTS];
        private final int[] shotY = new int[MAX_SHOTS];
        private final boolean[] shotOn = new boolean[MAX_SHOTS];

        private final int[] foeX  = new int[MAX_FOES];
        private final int[] foeY  = new int[MAX_FOES];
        private final int[] foeDX = new int[MAX_FOES];
        private final int[] foeDY = new int[MAX_FOES];
        private final int[] foeHp = new int[MAX_FOES];
        private final int[] foeKind = new int[MAX_FOES];
        private final int[] foePhase = new int[MAX_FOES];
        private final int[] foeFire = new int[MAX_FOES];

        private final int[] flakX = new int[MAX_FLAK];
        private final int[] flakY = new int[MAX_FLAK];
        private final int[] flakDX = new int[MAX_FLAK];
        private final int[] flakDY = new int[MAX_FLAK];
        private final boolean[] flakOn = new boolean[MAX_FLAK];

        private final int[] bitX = new int[MAX_BITS];
        private final int[] bitY = new int[MAX_BITS];
        private final int[] bitDX = new int[MAX_BITS];
        private final int[] bitDY = new int[MAX_BITS];
        private final int[] bitLife = new int[MAX_BITS];
        private final int[] bitCol = new int[MAX_BITS];

        private final int[] starY = new int[MAX_STARS];
        private final int[] starX = new int[MAX_STARS];
        private final int[] starV = new int[MAX_STARS];

        /* Key state is read from two places and merged; see poll(). */
        private volatile int pressedBits;

        /*
         * Cheap deterministic noise. java.util.Random exists, but this is a multiply and an
         * add, it never allocates, and a game does not need a good distribution -- it needs
         * the same one every time so that a bug is reproducible.
         */
        private int seed = 0x1234567;

        Canvas(StarRaidMIDlet owner) {
            super(false);            /* we handle keys ourselves, no automatic suppression */
            this.owner = owner;
            setFullScreenMode(true);
            w = getWidth();
            h = getHeight();
            best = 0;
            toTitle();
        }

        private int rnd(int n) {
            seed = seed * 1103515245 + 12345;
            int v = (seed >>> 16) & 0x7FFF;
            return (n > 0) ? (v % n) : 0;
        }

        /* ---- lifecycle ---------------------------------------------------------- */

        void start() {
            running = true;
            thread = new Thread(this);
            thread.start();
        }

        void stop()   { running = false; }
        void pause()  { paused = true; }
        void resume() { paused = false; }

        protected void hideNotify() { paused = true; }
        protected void showNotify() { paused = false; }

        /*
         * Keys arrive twice and both are used.
         *
         * getKeyStates() is the right tool for a game -- it reports what is held down now,
         * which is the question an action game asks -- but it only knows about the keys the
         * device maps to game actions. The core also sends digits, and a MIDlet that only
         * polled would ignore them. So the event pair maintains its own bitmask and poll()
         * merges the two, which means the game responds to whichever the machine sends.
         */
        protected void keyPressed(int code) {
            pressedBits |= bit(code);
        }

        protected void keyReleased(int code) {
            pressedBits &= ~bit(code);
        }

        private int bit(int code) {
            int action = 0;
            try {
                action = getGameAction(code);
            } catch (Exception e) {
                /* Some codes have no action. Not an error. */
            }
            if (action == UP    || code == KEY_NUM2) { return UP_PRESSED;    }
            if (action == DOWN  || code == KEY_NUM8) { return DOWN_PRESSED;  }
            if (action == LEFT  || code == KEY_NUM4) { return LEFT_PRESSED;  }
            if (action == RIGHT || code == KEY_NUM6) { return RIGHT_PRESSED; }
            if (action == FIRE  || code == KEY_NUM5 || code == KEY_NUM0) {
                return FIRE_PRESSED;
            }
            if (action == GAME_A || code == KEY_NUM1) { return GAME_A_PRESSED; }
            return 0;
        }

        private int poll() {
            return getKeyStates() | pressedBits;
        }

        /* ---- main loop ---------------------------------------------------------- */

        public void run() {
            long next = System.currentTimeMillis();

            System.out.println("[RAID] start, canvas=" + w + "x" + h);
            while (running) {
                if (paused) {
                    sleep(100);
                    next = System.currentTimeMillis();
                    continue;
                }

                int keys = poll();
                step(keys);
                draw(getGraphics());
                flushGraphics();

                next += FRAME_MS;
                long slack = next - System.currentTimeMillis();
                if (slack > 0) {
                    sleep((int) slack);
                } else {
                    /* Behind. Give the other threads a turn rather than spinning, and stop
                     * trying to catch up -- a game that runs the loop twice to make up
                     * time is a game that jumps. */
                    next = System.currentTimeMillis();
                    Thread.yield();
                }
            }
            System.out.println("[RAID] stopped, best=" + best);
        }

        private void sleep(int ms) {
            try {
                Thread.sleep(ms);
            } catch (InterruptedException e) {
                /* nothing to do */
            }
        }

        /* ---- state transitions -------------------------------------------------- */

        private void toTitle() {
            state = STATE_TITLE;
            stateTimer = 0;
            for (int i = 0; i < MAX_STARS; i++) {
                starX[i] = rnd(w > 0 ? w : 176);
                starY[i] = rnd(h > 0 ? h : 208);
                starV[i] = 1 + rnd(3);
            }
        }

        private void newGame() {
            state = STATE_PLAY;
            lives = 3;
            score = 0;
            wave  = 0;
            invuln = 40;
            cooldown = 0;
            shipX = (w / 2) << FP;
            shipY = (h - 24) << FP;
            for (int i = 0; i < MAX_SHOTS; i++) { shotOn[i] = false; }
            for (int i = 0; i < MAX_FOES;  i++) { foeHp[i]  = 0;     }
            for (int i = 0; i < MAX_FLAK;  i++) { flakOn[i] = false; }
            for (int i = 0; i < MAX_BITS;  i++) { bitLife[i] = 0;    }
            nextWave();
        }

        private void nextWave() {
            wave++;
            waveLeft = 4 + wave * 2;
            if (waveLeft > MAX_FOES * 3) {
                waveLeft = MAX_FOES * 3;
            }
            spawnTimer = 0;
        }

        /* ---- simulation --------------------------------------------------------- */

        private void step(int keys) {
            stateTimer++;
            stars();

            if (state == STATE_TITLE) {
                if (stateTimer > 8 && (keys & FIRE_PRESSED) != 0) {
                    newGame();
                }
                return;
            }
            if (state == STATE_OVER) {
                if (stateTimer > 20 && (keys & FIRE_PRESSED) != 0) {
                    toTitle();
                }
                return;
            }
            if (state == STATE_DEAD) {
                particles();
                if (stateTimer > 30) {
                    if (lives > 0) {
                        state = STATE_PLAY;
                        stateTimer = 0;
                        invuln = 50;
                        shipX = (w / 2) << FP;
                        shipY = (h - 24) << FP;
                        for (int i = 0; i < MAX_FLAK; i++) { flakOn[i] = false; }
                    } else {
                        state = STATE_OVER;
                        stateTimer = 0;
                        if (score > best) { best = score; }
                    }
                }
                return;
            }

            ship(keys);
            shots();
            spawn();
            foes();
            flak();
            particles();
            collide();

            if (waveLeft == 0 && countFoes() == 0) {
                nextWave();
            }
        }

        private void stars() {
            for (int i = 0; i < MAX_STARS; i++) {
                starY[i] += starV[i];
                if (starY[i] >= h) {
                    starY[i] = 0;
                    starX[i] = rnd(w);
                    starV[i] = 1 + rnd(3);
                }
            }
        }

        private void ship(int keys) {
            int speed = 3 << FP;

            if ((keys & LEFT_PRESSED)  != 0) { shipX -= speed; }
            if ((keys & RIGHT_PRESSED) != 0) { shipX += speed; }
            if ((keys & UP_PRESSED)    != 0) { shipY -= speed; }
            if ((keys & DOWN_PRESSED)  != 0) { shipY += speed; }

            int min = 6 << FP;
            if (shipX < min)             { shipX = min; }
            if (shipX > (w - 6) << FP)   { shipX = (w - 6) << FP; }
            if (shipY < (h / 3) << FP)   { shipY = (h / 3) << FP; }
            if (shipY > (h - 10) << FP)  { shipY = (h - 10) << FP; }

            if (cooldown > 0) { cooldown--; }
            if (invuln   > 0) { invuln--;   }

            if ((keys & (FIRE_PRESSED | GAME_A_PRESSED)) != 0 && cooldown == 0) {
                fire();
            }
        }

        private void fire() {
            for (int i = 0; i < MAX_SHOTS; i++) {
                if (!shotOn[i]) {
                    shotOn[i] = true;
                    shotX[i]  = shipX;
                    shotY[i]  = shipY - (8 << FP);
                    cooldown  = 4;
                    tone(84, 20);
                    return;
                }
            }
        }

        private void shots() {
            for (int i = 0; i < MAX_SHOTS; i++) {
                if (!shotOn[i]) { continue; }
                shotY[i] -= 8 << FP;
                if (shotY[i] < 0) { shotOn[i] = false; }
            }
        }

        private void spawn() {
            if (waveLeft <= 0) { return; }
            if (--spawnTimer > 0) { return; }

            spawnTimer = 12 - (wave > 8 ? 8 : wave);
            for (int i = 0; i < MAX_FOES; i++) {
                if (foeHp[i] > 0) { continue; }

                int kind = rnd(wave >= 3 ? 3 : 2);
                foeKind[i]  = kind;
                foeX[i]     = (8 + rnd(w - 16)) << FP;
                foeY[i]     = -(8 << FP);
                foePhase[i] = rnd(64);
                foeFire[i]  = 20 + rnd(40);
                if (kind == 0) {                       /* drifter: slow, weaves */
                    foeHp[i] = 1;
                    foeDX[i] = 0;
                    foeDY[i] = (1 << FP) + (wave << 4);
                } else if (kind == 1) {                /* diver: fast, straight */
                    foeHp[i] = 1;
                    foeDX[i] = 0;
                    foeDY[i] = (3 << FP) + (wave << 4);
                } else {                               /* hulk: tough, shoots */
                    foeHp[i] = 3;
                    foeDX[i] = (rnd(2) == 0 ? -1 : 1) << (FP - 1);
                    foeDY[i] = (1 << FP);
                }
                waveLeft--;
                return;
            }
        }

        private void foes() {
            for (int i = 0; i < MAX_FOES; i++) {
                if (foeHp[i] <= 0) { continue; }

                foePhase[i]++;
                foeY[i] += foeDY[i];
                if (foeKind[i] == 0) {
                    /* A weave without a sine table: a triangle wave reads the same in
                     * motion and costs an add. */
                    int p = foePhase[i] & 63;
                    foeX[i] += ((p < 32) ? 1 : -1) << (FP - 1);
                } else {
                    foeX[i] += foeDX[i];
                }

                if (foeX[i] < (6 << FP) || foeX[i] > (w - 6) << FP) {
                    foeDX[i] = -foeDX[i];
                    foeX[i] += foeDX[i];
                }
                if (foeY[i] > (h + 8) << FP) {
                    foeHp[i] = 0;
                    continue;
                }
                if (foeKind[i] == 2 && --foeFire[i] <= 0) {
                    foeFire[i] = 45 + rnd(40);
                    shootAt(foeX[i], foeY[i]);
                }
            }
        }

        private void shootAt(int fx, int fy) {
            for (int i = 0; i < MAX_FLAK; i++) {
                if (flakOn[i]) { continue; }

                int dx = shipX - fx;
                int dy = shipY - fy;
                int ax = dx < 0 ? -dx : dx;
                int ay = dy < 0 ? -dy : dy;
                int mag = (ax > ay) ? ax : ay;      /* Chebyshev; no square root needed */
                if (mag < (1 << FP)) { mag = 1 << FP; }

                flakOn[i] = true;
                flakX[i]  = fx;
                flakY[i]  = fy;
                flakDX[i] = (dx << FP) / mag * 2;
                flakDY[i] = (dy << FP) / mag * 2;
                return;
            }
        }

        private void flak() {
            for (int i = 0; i < MAX_FLAK; i++) {
                if (!flakOn[i]) { continue; }
                flakX[i] += flakDX[i];
                flakY[i] += flakDY[i];
                if (flakY[i] > h << FP || flakY[i] < 0 ||
                    flakX[i] < 0 || flakX[i] > w << FP) {
                    flakOn[i] = false;
                }
            }
        }

        private void particles() {
            for (int i = 0; i < MAX_BITS; i++) {
                if (bitLife[i] <= 0) { continue; }
                bitX[i] += bitDX[i];
                bitY[i] += bitDY[i];
                bitDY[i] += 12;                      /* a little gravity, for weight */
                bitLife[i]--;
            }
        }

        private void burst(int x, int y, int colour, int n) {
            for (int k = 0; k < n; k++) {
                for (int i = 0; i < MAX_BITS; i++) {
                    if (bitLife[i] > 0) { continue; }
                    bitX[i] = x;
                    bitY[i] = y;
                    bitDX[i] = (rnd(9) - 4) << (FP - 2);
                    bitDY[i] = (rnd(9) - 6) << (FP - 2);
                    bitLife[i] = 10 + rnd(12);
                    bitCol[i] = colour;
                    break;
                }
            }
        }

        private int countFoes() {
            int n = 0;
            for (int i = 0; i < MAX_FOES; i++) {
                if (foeHp[i] > 0) { n++; }
            }
            return n;
        }

        /* ---- collision ---------------------------------------------------------- */

        private boolean near(int ax, int ay, int bx, int by, int r) {
            int dx = (ax - bx) >> FP;
            int dy = (ay - by) >> FP;
            if (dx < 0) { dx = -dx; }
            if (dy < 0) { dy = -dy; }
            return dx < r && dy < r;
        }

        private void collide() {
            for (int s = 0; s < MAX_SHOTS; s++) {
                if (!shotOn[s]) { continue; }
                for (int f = 0; f < MAX_FOES; f++) {
                    if (foeHp[f] <= 0) { continue; }
                    if (!near(shotX[s], shotY[s], foeX[f], foeY[f], 7)) { continue; }

                    shotOn[s] = false;
                    if (--foeHp[f] <= 0) {
                        score += (foeKind[f] == 2) ? 50 : (foeKind[f] == 1 ? 20 : 10);
                        burst(foeX[f], foeY[f], 0xFFAA33, 8);
                        tone(60, 40);
                    } else {
                        burst(shotX[s], shotY[s], 0xFFFFFF, 2);
                    }
                    break;
                }
            }

            if (invuln > 0) { return; }

            for (int f = 0; f < MAX_FOES; f++) {
                if (foeHp[f] > 0 && near(shipX, shipY, foeX[f], foeY[f], 8)) {
                    foeHp[f] = 0;
                    burst(foeX[f], foeY[f], 0xFFAA33, 6);
                    hit();
                    return;
                }
            }
            for (int i = 0; i < MAX_FLAK; i++) {
                if (flakOn[i] && near(shipX, shipY, flakX[i], flakY[i], 6)) {
                    flakOn[i] = false;
                    hit();
                    return;
                }
            }
        }

        private void hit() {
            lives--;
            state = STATE_DEAD;
            stateTimer = 0;
            burst(shipX, shipY, 0x66CCFF, 16);
            tone(40, 200);
            System.out.println("[RAID] hit, lives=" + lives + " score=" + score);
        }

        /*
         * A noise, if the machine can make one.
         *
         * Wrapped because it must never be the reason the game stops. The port answers
         * these calls with a null device that accepts everything and plays nothing, so on
         * a Vita today this is silent -- but the call is left in, because a MIDlet that
         * only calls the audio API once audio works is a MIDlet that never tests it.
         */
        private void tone(int note, int ms) {
            try {
                Manager.playTone(note, ms, 40);
            } catch (Throwable t) {
                /* No sound. Not a reason to stop playing. */
            }
        }

        /* ---- drawing ------------------------------------------------------------ */

        private void draw(Graphics g) {
            g.setColor(0x000008);
            g.fillRect(0, 0, w, h);

            for (int i = 0; i < MAX_STARS; i++) {
                g.setColor(starV[i] > 2 ? 0xFFFFFF : (starV[i] > 1 ? 0x9999AA : 0x555566));
                g.fillRect(starX[i], starY[i], 1, starV[i] > 2 ? 2 : 1);
            }

            if (state == STATE_TITLE) {
                drawTitle(g);
                return;
            }

            for (int i = 0; i < MAX_FOES; i++) {
                if (foeHp[i] > 0) {
                    drawFoe(g, foeX[i] >> FP, foeY[i] >> FP, foeKind[i], foeHp[i]);
                }
            }

            g.setColor(0xFFEE44);
            for (int i = 0; i < MAX_SHOTS; i++) {
                if (shotOn[i]) {
                    g.fillRect((shotX[i] >> FP) - 1, shotY[i] >> FP, 2, 6);
                }
            }

            g.setColor(0xFF4466);
            for (int i = 0; i < MAX_FLAK; i++) {
                if (flakOn[i]) {
                    g.fillRect((flakX[i] >> FP) - 2, (flakY[i] >> FP) - 2, 4, 4);
                }
            }

            for (int i = 0; i < MAX_BITS; i++) {
                if (bitLife[i] > 0) {
                    g.setColor(bitLife[i] > 6 ? bitCol[i] : 0x884422);
                    g.fillRect(bitX[i] >> FP, bitY[i] >> FP, 2, 2);
                }
            }

            /* The ship blinks while it cannot be hit, which is how the player knows. */
            if (state == STATE_PLAY && (invuln == 0 || (invuln & 4) != 0)) {
                drawShip(g, shipX >> FP, shipY >> FP);
            }

            drawHud(g);

            if (state == STATE_OVER) {
                centre(g, 0xFF6677, "GAME OVER", h / 2 - 20);
                centre(g, 0xFFFFFF, "SCORE " + score, h / 2);
                centre(g, 0x88AACC, "BEST " + best, h / 2 + 16);
                if ((stateTimer & 16) != 0) {
                    centre(g, 0xFFFFFF, "FIRE TO CONTINUE", h / 2 + 40);
                }
            }
        }

        private void drawShip(Graphics g, int x, int y) {
            g.setColor(0x66CCFF);
            g.fillTriangle(x, y - 9, x - 7, y + 7, x + 7, y + 7);
            g.setColor(0xFFFFFF);
            g.fillRect(x - 1, y - 4, 2, 8);
            /* Engine flame, flickering, so the ship looks alive when standing still. */
            g.setColor((stateTimer & 2) == 0 ? 0xFF8800 : 0xFFCC33);
            g.fillRect(x - 2, y + 7, 4, 2 + (stateTimer & 2));
        }

        private void drawFoe(Graphics g, int x, int y, int kind, int hp) {
            if (kind == 0) {
                g.setColor(0x66FF88);
                g.fillTriangle(x, y + 7, x - 7, y - 5, x + 7, y - 5);
                g.setColor(0x115522);
                g.fillRect(x - 2, y - 3, 4, 4);
            } else if (kind == 1) {
                g.setColor(0xFFAA44);
                g.fillRect(x - 6, y - 4, 12, 8);
                g.setColor(0x552200);
                g.fillRect(x - 2, y - 1, 4, 2);
            } else {
                g.setColor(hp > 2 ? 0xCC66FF : (hp > 1 ? 0xAA44DD : 0x772299));
                g.fillRect(x - 9, y - 6, 18, 12);
                g.setColor(0x220033);
                g.fillRect(x - 5, y - 2, 10, 4);
                g.setColor(0xFFFFFF);
                g.fillRect(x - 9, y + 6, 18, 1);
            }
        }

        private void drawHud(Graphics g) {
            g.setColor(0xFFFFFF);
            g.drawString("S" + score, 2, 0, Graphics.TOP | Graphics.LEFT);
            g.drawString("W" + wave, w / 2 - 8, 0, Graphics.TOP | Graphics.LEFT);
            g.setColor(0x66CCFF);
            for (int i = 0; i < lives; i++) {
                g.fillTriangle(w - 6 - i * 9, 2, w - 11 - i * 9, 11, w - 1 - i * 9, 11);
            }
        }

        private void drawTitle(Graphics g) {
            centre(g, 0x66CCFF, "STAR RAID", h / 3);
            centre(g, 0x668899, "vitakvm / phoneME", h / 3 + 18);
            if ((stateTimer & 16) != 0) {
                centre(g, 0xFFFFFF, "PRESS FIRE", h / 2 + 20);
            }
            centre(g, 0x556677, "PAD MOVE", h / 2 + 46);
            centre(g, 0x556677, "FIRE SHOOT", h / 2 + 60);
            if (best > 0) {
                centre(g, 0x88AACC, "BEST " + best, h / 2 + 84);
            }
            /* A ship on the title screen, flying, so a still picture of a hung machine
             * cannot be mistaken for a running one. */
            drawShip(g, w / 2, h - 30 - ((stateTimer / 2) % 12));
        }

        private void centre(Graphics g, int colour, String s, int y) {
            g.setColor(colour);
            g.drawString(s, w / 2, y, Graphics.TOP | Graphics.HCENTER);
        }
    }
}
