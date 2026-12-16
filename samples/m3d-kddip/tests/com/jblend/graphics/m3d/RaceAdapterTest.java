// SPDX-License-Identifier: MIT
package com.jblend.graphics.m3d;

import com.micromidp.m3d.Circuit;
import com.micromidp.m3d.MIDletRaceRenderer;
import com.micromidp.m3d.Scene;
import javax.microedition.lcdui.Graphics;
import java.io.PrintStream;

/** Follows batches at the JBlend API boundary; never substitutes for a real MIDlet run. */
public final class RaceAdapterTest {
    private static void check(boolean ok, String message) {
        if (!ok) throw new AssertionError(message);
    }

    private static final class Recorder extends Graphics implements Graphics3D {
        private final int tx, ty, w, h, x0, y0, vw, vh;
        private RenderContext3D context;
        private int batches, flushes, fills, overlays, clipped, padding, nonzero;
        private boolean depthOpen;
        private long hash;
        private PrintStream replay;
        private int rgb;

        Recorder(int w, int h, int tx, int ty) {
            this.w = w;
            this.h = h;
            this.tx = tx;
            this.ty = ty;
            vw = Math.max(1, Math.min(w, h * 240 / 320));
            vh = Math.max(1, Math.min(h, w * 320 / 240));
            x0 = (w - vw) / 2;
            y0 = (h - vh) / 2;
        }

        long frame(MIDletRaceRenderer renderer, Circuit circuit) {
            batches = flushes = fills = overlays = clipped = padding = nonzero = 0;
            depthOpen = false;
            hash = 1;
            renderer.paint(this, circuit);
            check(batches >= 3 && flushes == 1 && !depthOpen, "all batches in one depth pass");
            check(fills > 100 && overlays > 10, "LCDUI scenery and HUD flank the 3D pass");
            check(clipped > 0 && nonzero > 200, "camera-space geometry crosses the near plane");
            check(padding > 0, "last batch leaves explicitly clipped padding");
            return hash;
        }

        public void setColor(int color) { rgb = color; }
        public void fillRect(int x, int y, int width, int height) {
            check(!depthOpen, "2D cannot run before a native depth pass closes");
            check(x >= 0 && y >= 0 && x + width <= w && y + height <= h, "2D bounds");
            fills++;
            if (replay != null) replay.println("R "+x+" "+y+" "+width+" "+height+" "+rgb);
            if (flushes != 0) overlays++;
        }
        public void drawLine(int x, int y, int xx, int yy) {
            check(flushes == 1 && !depthOpen, "HUD minimap lines follow 3D flush");
            if (replay != null) replay.println("L "+x+" "+y+" "+xx+" "+yy+" "+rgb);
        }
        public int getTranslateX() { return tx; }
        public int getTranslateY() { return ty; }

        public void setRenderContext(RenderContext3D value) { context = value; }

        public void drawPrimitive(PrimitiveArray batch, boolean update) {
            check(!update && flushes == 0 && fills > 0, "one unbroken depth pass after background");
            if (padding != 0) throw new AssertionError("only the last batch may contain padding");
            depthOpen = true;
            batches++;
            check(batch.getType() == Primitive.TYPE_TRIANGLE &&
                  batch.getParam() == Primitive.COLOR_PER_FACE &&
                  batch.numPrimitive() <= 255, "JBlend batch is colored triangle array");
            Camera cam = context.camera;
            check(cam.getProjectionPolicy() == Camera.PERSPECTIVE_PROJECTION &&
                  cam.near == 78 && cam.far == 192*31, "Circuit near/far and perspective");
            check(cam.a == (w*240*78 + vw*271/2)/(vw*271) &&
                  cam.b == (h*320*78 + vh*271/2)/(vh*271), "JBlend near-plane units");
            check(context.centerX == x0 + 120*vw/240 + tx &&
                  context.centerY == y0 + 107*vh/320 + ty, "translated focal center");
            check(context.clipX == x0 + tx && context.clipY == y0 + ty &&
                  context.clipW == vw && context.clipH == vh, "translated native clip");
            if (replay != null && batches == 1)
                replay.println("P "+context.centerX+" "+context.centerY+" "+cam.near+" "+cam.far
                    +" "+cam.a+" "+cam.b+" "+context.clipX+" "+context.clipY
                    +" "+context.clipW+" "+context.clipH);
            int[] v = batch.getVertexArray(), col = batch.getColorArray();
            for (int i=0; i<col.length; i++) {
                int j = 9*i, a = v[j+2], b = v[j+5], c = v[j+8];
                if (replay != null)
                    replay.println("T "+col[i]+" "+v[j]+" "+v[j+1]+" "+a+" "+v[j+3]+" "+v[j+4]
                        +" "+b+" "+v[j+6]+" "+v[j+7]+" "+c);
                if (a == 0 && b == 0 && c == 0) { padding++; continue; }
                check(padding == 0, "no active triangles after padding");
                if ((a < cam.near || b < cam.near || c < cam.near) &&
                    (a >= cam.near || b >= cam.near || c >= cam.near)) clipped++;
                nonzero++;
                if ((v[j] | v[j+3] | v[j+6]) != 0)
                    hash = hash*31 + v[j]*3L + v[j+3]*5L + v[j+6]*7L + a*11L + col[i]*13L;
            }
        }

        public void flush() {
            check(depthOpen, "only close a real depth pass");
            depthOpen = false;
            flushes++;
            if (replay != null) replay.println("F");
        }

        public void drawPrimitive(Primitive[] p, boolean update) { throw new AssertionError(); }
        public void drawFigure(Figure f, boolean update) { throw new AssertionError(); }
        public void drawPointSprite(PointSpriteArray p, boolean update) { throw new AssertionError(); }
        public void drawPointSprite(PointSprite[] p, boolean update) { throw new AssertionError(); }
        public void drawCommandList(CommandList c, boolean update) { throw new AssertionError(); }
    }

    private static void capture(MIDletRaceRenderer adapter, Circuit c, String path) throws Exception {
        Recorder g = new Recorder(240,320,0,0);
        g.replay = new PrintStream(path, "US-ASCII");
        try { g.frame(adapter,c); }
        finally { g.replay.close(); }
    }

    public static void main(String[] args) throws Exception {
        Circuit c = new Circuit();
        MIDletRaceRenderer a = new MIDletRaceRenderer(240,320);
        Recorder nativeSize = new Recorder(240,320,0,0);
        long title = nativeSize.frame(a,c);
        check(nativeSize.frame(a,c) == title, "repeated paint submits identical geometry");
        c.step(0, Scene.FIRE);
        for (int i=0; i<152; i++) c.step(Scene.UP,0);
        check(nativeSize.frame(a,c) != title, "throttle advances world geometry");
        Circuit noSteer = new Circuit();
        noSteer.step(0, Scene.FIRE);
        for (int i=0; i<162; i++) noSteer.step(Scene.UP,0);
        for (int i=0; i<10; i++) c.step(Scene.UP|Scene.RIGHT, 0);
        check(nativeSize.frame(a,c) != nativeSize.frame(a,noSteer),
              "steered and neutral inputs submit different geometry at equal simulation time");
        MIDletRaceRenderer b = new MIDletRaceRenderer(176,210);
        Recorder small = new Recorder(176,210,11,15);
        check(small.frame(b,c) == nativeSize.frame(a,c), "resizing changes projection, not world geometry");
        if (args.length > 0) {
            Circuit demo = new Circuit();
            capture(a,demo,args[0]+"/title.trace");
            demo.step(0,Scene.FIRE);
            for (int i=0; i<140; i++) demo.step(Scene.UP,0);
            capture(a,demo,args[0]+"/grid.trace");
            for (int i=0; i<100; i++) demo.step(i>=60 && i<79 ? Scene.UP|Scene.LEFT : Scene.UP,0);
            demo.step(Scene.UP,Scene.FIRE);
            for (int i=0; i<12; i++) demo.step(Scene.UP,0);
            capture(a,demo,args[0]+"/boost.trace");
        }
        System.out.println("RaceAdapterTest PASS: JBlend batches, native camera units, clip, depth lifecycle, 2D overlay ordering and input");
    }
}
