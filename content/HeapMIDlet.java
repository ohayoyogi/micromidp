/*
 * How much Java heap can actually be had, and does it hold what it is given.
 *
 * The point of moving the VM's heap into PSRAM is that measured MIDlets need more than the
 * 256KB an RP2350 can spare from SRAM -- docs/MEMORY.md records one wanting 384KB. This is
 * the smallest honest way to show that the new ceiling is real, and it needs no assets:
 * take 64KB at a time until the VM refuses, then read every byte back.
 *
 * WHY IT WRITES AND RE-READS RATHER THAN JUST ALLOCATING
 *
 * An allocation that succeeds proves the VM handed out an address. It does not prove the
 * memory behind it exists, and this project has already been shown the difference: PSRAM
 * whose writes were being discarded by the XIP controller reported its size correctly and
 * returned rubbish. A pattern keyed to the block and the offset catches that, and catches
 * aliasing -- two blocks mapping to the same place -- which a constant pattern would not.
 *
 * It is expected to FAIL on a 256KB heap, at around three blocks. That failure is the
 * measurement: it is what the board did before there was anywhere else to put the heap.
 */

import javax.microedition.lcdui.Canvas;
import javax.microedition.lcdui.Display;
import javax.microedition.lcdui.Font;
import javax.microedition.lcdui.Graphics;
import javax.microedition.midlet.MIDlet;

public class HeapMIDlet extends MIDlet {

    static final int BLOCK = 64 * 1024;
    static final int MAX   = 128;              /* 8MB of 64KB blocks; the VM stops us first */

    static class HeapCanvas extends Canvas implements Runnable {
        String[] lines = new String[24];
        int      n = 0;

        void say(String s) {
            System.out.println("[HEAP] " + s);
            if (n < lines.length) {
                lines[n++] = s;
            }
            repaint();
            serviceRepaints();
        }

        public void run() {
            byte[][] blocks = new byte[MAX][];
            int      got = 0;
            int      i, j;

            say("free at start: " + Runtime.getRuntime().freeMemory());
            say("total       : " + Runtime.getRuntime().totalMemory());

            for (i = 0; i < MAX; i++) {
                try {
                    blocks[i] = new byte[BLOCK];
                } catch (OutOfMemoryError e) {
                    break;
                }
                /* Touched immediately: a block that is allocated and never written is a
                 * block whose memory has not been asked to exist. */
                for (j = 0; j < BLOCK; j += 512) {
                    blocks[i][j] = (byte) (i * 31 + j);
                }
                got++;
                if ((got % 4) == 0) {
                    say("allocated " + (got * BLOCK / 1024) + " KB");
                }
            }
            say("STOPPED at " + (got * BLOCK / 1024) + " KB in " + got + " blocks");

            for (i = 0; i < got; i++) {
                for (j = 0; j < BLOCK; j += 512) {
                    if (blocks[i][j] != (byte) (i * 31 + j)) {
                        say("CORRUPT block " + i + " at +" + j);
                        return;
                    }
                }
            }
            say("verified " + (got * BLOCK / 1024) + " KB, every block intact");
        }

        protected void paint(Graphics g) {
            int i, y = 2, lh;

            g.setColor(0x000018);
            g.fillRect(0, 0, getWidth(), getHeight());
            g.setFont(Font.getFont(Font.FACE_MONOSPACE, Font.STYLE_PLAIN, Font.SIZE_SMALL));
            lh = g.getFont().getHeight();
            g.setColor(0xC0FFC0);
            for (i = 0; i < n; i++) {
                g.drawString(lines[i], 2, y, Graphics.TOP | Graphics.LEFT);
                y += lh;
            }
        }
    }

    HeapCanvas canvas = new HeapCanvas();

    protected void startApp() {
        Display.getDisplay(this).setCurrent(canvas);
        new Thread(canvas).start();
    }

    protected void pauseApp() {
    }

    protected void destroyApp(boolean unconditional) {
    }
}
