import javax.microedition.lcdui.Canvas;
import javax.microedition.lcdui.Display;
import javax.microedition.lcdui.Font;
import javax.microedition.lcdui.Graphics;
import javax.microedition.lcdui.Image;
import javax.microedition.midlet.MIDlet;

/**
 * Frame-rate reference for the vitakvm core.
 *
 * "Is it fast enough to play something?" cannot be answered by a single FPS number,
 * because the two things that could be slow are independent:
 *
 *   - the INTERPRETER (game logic: miniJVM has no JIT on 32-bit, B-18), and
 *   - the DRAW PIPELINE (Graphics -> MIDPath virtual toolkit -> updateARGBPixels ->
 *     refreshVideoNative -> the core's framebuffer).
 *
 * So this measures them separately, one phase at a time, and reports each. A phase that
 * draws nothing but still runs slowly means the interpreter; a phase that draws a lot and
 * collapses means the pipeline; the CPU phase pins the interpreter on its own.
 *
 * Everything is shown ON SCREEN in large text, because a handheld has no console -- and
 * also written to System.out, which the core mirrors into core.log.
 *
 * Phases, each run for PHASE_MS of wall clock:
 *   CLR   fill the whole canvas once per frame -- the floor for any full-screen game
 *   RECT  200 small filled rectangles        -- primitive throughput
 *   LINE  500 lines                          -- primitive throughput, different path
 *   IMG   200 blits of a 32x32 image         -- what sprite-based games actually do
 *   TEXT  50 drawString calls                -- font rendering
 *   CPU   integer work, minimal drawing      -- interpreter alone, no pipeline
 */
public class BenchMIDlet extends MIDlet {

    static final int PHASE_MS = 3000;
    static final String[] NAMES = {"CLR", "RECT", "LINE", "IMG", "TEXT", "CPU"};

    /* How long to wait for the screen before giving up. Generous: on a microcontroller the
     * first paint comes after the whole UI stack has initialised. */
    static final int SHOWN_TIMEOUT_MS = 10000;
    static final int N_PHASES = 6;

    static class BenchCanvas extends Canvas implements Runnable {

        volatile boolean running = true;
        int phase = 0;
        int frames = 0;
        /*
         * Paints that actually happened, counted inside paint().
         *
         * NOT the same as frames, and the difference is the whole reason this exists. The
         * loop below asks for a repaint and waits for it, which on a canvas that is not
         * shown is two calls that return immediately -- repaint() queues nothing when
         * isShown() is false, so serviceRepaints() has nothing to wait for. The loop then
         * spins at the speed of System.currentTimeMillis() and reports it as a frame rate.
         *
         * It did: 22,227 fps for every phase including CPU, on an RP2350 at 176x220, which
         * is 1.7 GB/s of fill and would have been a plausible-looking line to paste into a
         * results table. Reporting what was counted rather than what was requested is the
         * fix, and the two disagreeing is now itself the diagnostic.
         */
        int paints = 0;
        long phaseStart = 0;
        int[] fps10 = new int[N_PHASES];      /* FPS * 10, so one decimal without floats */
        boolean done = false;
        int cpuSink = 0;                       /* keeps the CPU loop from being optimised away */
        Image sprite = null;
        int w, h;

        BenchCanvas() {
            w = getWidth();
            h = getHeight();
            for (int i = 0; i < N_PHASES; i++) {
                fps10[i] = -1;
            }
            try {
                sprite = Image.createImage(32, 32);
                Graphics sg = sprite.getGraphics();
                sg.setColor(0x40C0FF);
                sg.fillRect(0, 0, 32, 32);
                sg.setColor(0xFFFFFF);
                sg.drawRect(2, 2, 27, 27);
                sg.setColor(0xFF4040);
                sg.fillRect(10, 10, 12, 12);
            } catch (Throwable t) {
                System.out.println("[BENCH] createImage failed: " + t);
                sprite = null;
            }
        }

        public void run() {
            System.out.println("[BENCH] start, canvas=" + w + "x" + h);

            /*
             * Wait to be visible before starting the clock.
             *
             * startApp calls setCurrent and then starts this thread, which does not mean
             * the canvas is on screen yet -- and if something else holds the screen, it
             * may never be. Measuring through that produces numbers that describe an
             * empty loop.
             */
            long waited = 0;
            while (running && !isShown() && waited < SHOWN_TIMEOUT_MS) {
                try { Thread.sleep(50); } catch (InterruptedException e) { }
                waited += 50;
            }
            if (!isShown()) {
                System.out.println("[BENCH] ABORT: the canvas is not shown after "
                        + waited + "ms. Something else has the screen; any number "
                        + "measured now would describe an empty loop, so none is printed.");
                return;
            }
            if (waited > 0) {
                System.out.println("[BENCH] became visible after " + waited + "ms");
            }

            phaseStart = System.currentTimeMillis();
            while (running && !done) {
                repaint();
                /* Block until the paint has actually been serviced. This is not enough on
                 * its own -- see the comment on paints -- so the result uses what paint()
                 * counted, not what this loop asked for. */
                serviceRepaints();
                frames++;

                long now = System.currentTimeMillis();
                long elapsed = now - phaseStart;
                if (elapsed >= PHASE_MS) {
                    /*
                     * paints, not frames. If they differ, the loop ran without the screen
                     * and the honest answer is to say so rather than divide.
                     */
                    int f10 = (int) ((paints * 10000L) / elapsed);
                    fps10[phase] = (paints > 0) ? f10 : -1;
                    System.out.println("[BENCH] " + w + "x" + h + " "
                            + NAMES[phase] + " paints=" + paints
                            + (paints == frames ? "" : " (requested " + frames + ")")
                            + " ms=" + elapsed
                            + (paints > 0 ? " fps=" + (f10 / 10) + "." + (f10 % 10)
                                          : " NOT MEASURED: nothing was painted"));
                    phase++;
                    frames = 0;
                    paints = 0;
                    phaseStart = System.currentTimeMillis();
                    if (phase >= N_PHASES) {
                        done = true;
                        /*
                         * One line carrying every number and the size they were measured
                         * at. The per-phase lines above are for watching it run; this is
                         * the one worth pasting, and a result without its resolution
                         * cannot be compared against anything -- CLR and IMG scale with
                         * area, CPU does not.
                         */
                        int measured = 0;
                        for (int i = 0; i < N_PHASES; i++) {
                            if (fps10[i] >= 0) {
                                measured++;
                            }
                        }
                        StringBuffer sb = new StringBuffer();
                        sb.append("[BENCH] RESULT ").append(w).append("x").append(h);
                        for (int i = 0; i < N_PHASES; i++) {
                            sb.append(" ").append(NAMES[i]).append("=");
                            if (fps10[i] < 0) {
                                sb.append("-");
                            } else {
                                sb.append(fps10[i] / 10).append(".").append(fps10[i] % 10);
                            }
                        }
                        System.out.println(sb.toString());
                        /* Said plainly, because a RESULT line is the thing that gets
                         * pasted into a table and a "-" is easy to read past. */
                        if (measured < N_PHASES) {
                            System.out.println("[BENCH] INVALID: " + (N_PHASES - measured)
                                    + " of " + N_PHASES + " phases painted nothing. "
                                    + "Do not use this line.");
                        }
                        System.out.println("[BENCH] done (sink=" + cpuSink + ")");
                        repaint();
                    }
                }
            }
        }

        private void drawWorkload(Graphics g) {
            int i;
            switch (phase) {
            case 0:                                    /* CLR */
                g.setColor((frames & 1) == 0 ? 0x102040 : 0x203050);
                g.fillRect(0, 0, w, h);
                break;
            case 1:                                    /* RECT */
                g.setColor(0x101010);
                g.fillRect(0, 0, w, h);
                for (i = 0; i < 200; i++) {
                    g.setColor((i * 2654435761L & 0xFFFFFF) == 0 ? 0x808080 : (int) ((i * 37 * 2654435761L) & 0xFFFFFF));
                    g.fillRect((i * 13) % w, (i * 7) % h, 10, 8);
                }
                break;
            case 2:                                    /* LINE */
                g.setColor(0x101010);
                g.fillRect(0, 0, w, h);
                g.setColor(0x60FF60);
                for (i = 0; i < 500; i++) {
                    g.drawLine((i * 11) % w, 0, w - ((i * 5) % w), h);
                }
                break;
            case 3:                                    /* IMG */
                g.setColor(0x101010);
                g.fillRect(0, 0, w, h);
                if (sprite != null) {
                    for (i = 0; i < 200; i++) {
                        g.drawImage(sprite, (i * 17) % w, (i * 23) % h,
                                Graphics.TOP | Graphics.LEFT);
                    }
                }
                break;
            case 4:                                    /* TEXT */
                g.setColor(0x101010);
                g.fillRect(0, 0, w, h);
                g.setColor(0xFFFFFF);
                for (i = 0; i < 50; i++) {
                    g.drawString("frame " + frames, 2, (i * 9) % h,
                            Graphics.TOP | Graphics.LEFT);
                }
                break;
            default:                                   /* CPU: no drawing worth measuring */
                g.setColor(0x301010);
                g.fillRect(0, 0, w, 12);
                {
                    int acc = cpuSink;
                    for (i = 0; i < 200000; i++) {
                        acc = acc * 31 + i;
                        acc ^= (acc >>> 7);
                    }
                    cpuSink = acc;
                }
                break;
            }
        }

        protected void paint(Graphics g) {
            paints++;
            if (done) {
                paintResults(g);
                return;
            }
            drawWorkload(g);

            /* Current phase label, small and out of the way. */
            g.setColor(0xFFFF00);
            g.drawString(NAMES[phase] + " " + frames, 2, h - 14,
                    Graphics.TOP | Graphics.LEFT);
        }

        private void paintResults(Graphics g) {
            g.setColor(0x000020);
            g.fillRect(0, 0, w, h);

            Font big = Font.getFont(Font.FACE_MONOSPACE, Font.STYLE_BOLD, Font.SIZE_LARGE);
            g.setFont(big);
            int lh = big.getHeight();
            int y = 2;

            g.setColor(0xFFFF80);
            g.drawString("FPS", 2, y, Graphics.TOP | Graphics.LEFT);
            y += lh;

            g.setColor(0xFFFFFF);
            for (int i = 0; i < N_PHASES; i++) {
                int f10 = fps10[i];
                String v = (f10 < 0) ? "-" : ((f10 / 10) + "." + (f10 % 10));
                g.drawString(NAMES[i] + " " + v, 2, y, Graphics.TOP | Graphics.LEFT);
                y += lh;
            }
            g.setColor(0x80FF80);
            g.drawString(w + "x" + h, 2, y, Graphics.TOP | Graphics.LEFT);
        }

        protected void keyPressed(int keyCode) {
            /* Restart only once a run has finished. Restarting mid-run used to spawn a
             * second measuring thread, and two threads sharing the counters produced
             * nonsense (a phase reporting 3 frames, another reporting its result twice).
             * Keys are ignored while measuring. */
            if (!done) {
                System.out.println("[BENCH] key ignored while measuring (" + keyCode + ")");
                return;
            }
            System.out.println("[BENCH] restart (key=" + keyCode + ")");
            for (int i = 0; i < N_PHASES; i++) {
                fps10[i] = -1;
            }
            phase = 0;
            frames = 0;
            done = false;
            phaseStart = System.currentTimeMillis();
            new Thread(this).start();
        }
    }

    private BenchCanvas canvas = new BenchCanvas();

    protected void startApp() {
        System.out.println("[BENCH] startApp");
        Display.getDisplay(this).setCurrent(canvas);
        new Thread(canvas).start();
    }

    protected void pauseApp() {
    }

    protected void destroyApp(boolean unconditional) {
        canvas.running = false;
        System.out.println("[BENCH] destroyApp");
    }
}
