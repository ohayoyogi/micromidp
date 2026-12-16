// SPDX-License-Identifier: MIT
package com.micromidp.m3d;

import com.jblend.graphics.m3d.Camera;
import com.jblend.graphics.m3d.Graphics3D;
import com.jblend.graphics.m3d.Primitive;
import com.jblend.graphics.m3d.PrimitiveArray;
import com.jblend.graphics.m3d.RenderContext3D;
import javax.microedition.lcdui.Graphics;

/**
 * Presents Violet Pass's original geometry through the KDDIP system API.
 * The application has no geometry rasterizer or depth buffer: the screen
 * background and HUD use LCDUI, and each 3D batch is drawn by microMIDP.
 */
public final class MIDletRaceRenderer extends Surface {
    private static final int LOGICAL_W = 240, LOGICAL_H = 320;
    private static final int BATCH = 128;

    private final RenderContext3D context = new RenderContext3D();
    private final Camera camera = new Camera(Camera.PERSPECTIVE_PROJECTION);
    private final PrimitiveArray triangles =
            new PrimitiveArray(Primitive.TYPE_TRIANGLE, BATCH, Primitive.COLOR_PER_FACE);
    private final int[] xyz = triangles.getVertexArray(), colors = triangles.getColorArray();
    private final int targetW, targetH, x0, y0, viewW, viewH;
    private Graphics lcd;
    private Graphics3D m3d;
    private int count;
    private boolean open;

    /** The dimensions are those of the complete LCDUI canvas/image being painted. */
    public MIDletRaceRenderer(int width, int height) {
        if (width < 1 || height < 1) throw new IllegalArgumentException("viewport");
        targetW = width;
        targetH = height;
        viewW = Math.max(1, Math.min(width, height * LOGICAL_W / LOGICAL_H));
        viewH = Math.max(1, Math.min(height, width * LOGICAL_H / LOGICAL_W));
        x0 = (width - viewW) / 2;
        y0 = (height - viewH) / 2;
        context.setCamera(camera);
    }

    public void paint(Graphics target, Circuit circuit) {
        if (!(target instanceof Graphics3D))
            throw new IllegalStateException("Violet Pass requires the microMIDP KDDIP profile");
        if (lcd != null) throw new IllegalStateException("nested paint");
        lcd = target;
        m3d = (Graphics3D) target;
        count = 0;
        open = false;
        try {
            m3d.setRenderContext(context);
            circuit.render(this);
        } finally {
            try {
                finishGeometry();
            } finally {
                lcd = null;
                m3d = null;
                open = false;
                count = 0;
            }
        }
    }

    public void clear(int rgb) {
        finishGeometry();
        lcd.setColor(0x141428);
        lcd.fillRect(0, 0, targetW, targetH);
        lcd.setColor(rgb);
        lcd.fillRect(x0, y0, viewW, viewH);
    }

    public void rect(int x, int y, int w, int h, int rgb) {
        finishGeometry();
        if (w <= 0 || h <= 0) return;
        int x1 = sx(Math.max(0, x)), y1 = sy(Math.max(0, y));
        int x2 = sx(Math.min(LOGICAL_W, x+w)), y2 = sy(Math.min(LOGICAL_H, y+h));
        if (x2 <= x1 || y2 <= y1) return;
        lcd.setColor(rgb & 0xffffff);
        lcd.fillRect(x1, y1, x2-x1, y2-y1);
    }

    public void line(int x, int y, int xx, int yy, int rgb) {
        finishGeometry();
        lcd.setColor(rgb & 0xffffff);
        lcd.drawLine(sx(x), sy(y), sx(xx), sy(yy));
    }

    public void perspective(int centerX, int centerY, int focal, int near, int far) {
        finishGeometry();
        // The native profile's setPerspectiveWH accepts near-plane dimensions
        // in model units. Derive them from Circuit's logical focal length.
        int width = planeSize(targetW, LOGICAL_W, viewW, near, focal);
        int height = planeSize(targetH, LOGICAL_H, viewH, near, focal);
        camera.setPerspectiveWH(near, far, width, height);
        // The native profile's clip and centre are in target rather than LCDUI
        // user coordinates, so explicitly carry over the Graphics translation.
        int tx = lcd.getTranslateX(), ty = lcd.getTranslateY();
        context.setClipRect(x0 + tx, y0 + ty, viewW, viewH);
        context.setScreenCenter(sx(centerX) + tx, sy(centerY) + ty);
    }

    private static int planeSize(int target, int logical, int viewport, int near, int focal) {
        long denominator = (long) viewport * focal;
        return Math.max(1, (int) (((long) target * logical * near + denominator / 2) / denominator));
    }

    public void triangle(int ax, int ay, int az, int bx, int by, int bz,
                         int cx, int cy, int cz, int rgb) {
        int k = count * 9;
        xyz[k] = ax; xyz[k+1] = ay; xyz[k+2] = az;
        xyz[k+3] = bx; xyz[k+4] = by; xyz[k+5] = bz;
        xyz[k+6] = cx; xyz[k+7] = cy; xyz[k+8] = cz;
        colors[count++] = rgb;
        if (count == BATCH) sendBatch();
    }

    public void quad(int ax, int ay, int az, int bx, int by, int bz,
                     int cx, int cy, int cz, int dx, int dy, int dz, int rgb) {
        triangle(ax,ay,az,bx,by,bz,cx,cy,cz,rgb);
        triangle(ax,ay,az,cx,cy,cz,dx,dy,dz,rgb);
    }

    private void sendBatch() {
        int used = count;
        count = 0;
        // PrimitiveArray has a fixed size. Unused triangles are outside the
        // supported near plane; clear Z rather than allocate in a frame.
        for (int i = used * 9; i < xyz.length; i += 3) xyz[i+2] = 0;
        open = true;
        m3d.drawPrimitive(triangles, false);
    }

    private void finishGeometry() {
        try {
            if (count != 0) sendBatch();
        } finally {
            // Every batch in the geometry pass shares native depth. End that
            // pass before LCDUI writes the HUD, or the next frame begins.
            if (open) {
                open = false;
                m3d.flush();
            }
        }
    }

    private int sx(int x) { return x0 + x * viewW / LOGICAL_W; }
    private int sy(int y) { return y0 + y * viewH / LOGICAL_H; }
}
