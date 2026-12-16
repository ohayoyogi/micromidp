/* microMIDP KDDIP regression test. SPDX-License-Identifier: GPL-2.0-only */
import javax.microedition.lcdui.Canvas;
import javax.microedition.lcdui.Display;
import javax.microedition.lcdui.Graphics;
import javax.microedition.lcdui.Image;
import javax.microedition.midlet.MIDlet;
import com.jblend.graphics.m3d.Camera;
import com.jblend.graphics.m3d.Graphics3D;
import com.jblend.graphics.m3d.Primitive;
import com.jblend.graphics.m3d.PrimitiveArray;
import com.jblend.graphics.m3d.RenderContext3D;

public final class DepthTargetTest extends MIDlet {
    protected void startApp() { Display.getDisplay(this).setCurrent(new Scene()); }
    protected void pauseApp() {}
    protected void destroyApp(boolean unconditional) {}

    static final class Scene extends Canvas {
        private boolean tested;
        private int failures;

        protected void paint(Graphics g) {
            if (tested) return;
            tested = true;
            g.setColor(0);
            g.fillRect(0, 0, getWidth(), getHeight());
            Graphics3D display = renderer(g, 100, 110);
            display.drawPrimitive(triangle(100, 0xff0000), false);

            Image a = black(64, 64), b = black(64, 64), c = black(56, 72);
            Graphics3D first = renderer(a.getGraphics(), 32, 32);
            Graphics3D alias = renderer(a.getGraphics(), 32, 32);
            Graphics3D second = renderer(b.getGraphics(), 32, 32);
            Graphics3D different = renderer(c.getGraphics(), 28, 36);

            first.drawPrimitive(triangle(100, 0xff0000), false);
            second.drawPrimitive(triangle(800, 0x00ff00), false);
            color("equal-size independent target", b, 32, 32, 0x00ff00);
            different.drawPrimitive(triangle(1400, 0x00ff00), true);
            color("different-size target", c, 28, 36, 0x00ff00);
            second.flush();
            alias.drawPrimitive(triangle(1400, 0x0000ff), true);
            color("same Image, new Graphics, after A/B/C interleave and flush(B)",
                  a, 32, 32, 0xff0000);

            alias.drawPrimitive(triangle(1400, 0x0000ff), false);
            color("update(true) closes A's previous pass", a, 32, 32, 0x0000ff);
            alias.flush();
            first.drawPrimitive(triangle(2000, 0x00ff00), true);
            color("flush(A) closes its own pass", a, 32, 32, 0x00ff00);

            display.drawPrimitive(triangle(1500, 0x0000ff), true);
            g.drawImage(a, 5, 160, Graphics.TOP | Graphics.LEFT);
            g.drawImage(b, 79, 160, Graphics.TOP | Graphics.LEFT);
            g.drawImage(c, 153, 160, Graphics.TOP | Graphics.LEFT);
            System.out.println("m3d-depth-image failures: " + failures);
        }

        private static Graphics3D renderer(Graphics g, int cx, int cy) {
            RenderContext3D c = new RenderContext3D();
            c.setCamera(new Camera(Camera.PARALLEL_PROJECTION));
            c.setScreenCenter(cx, cy);
            Graphics3D drawing = (Graphics3D) g;
            drawing.setRenderContext(c);
            return drawing;
        }

        private static Image black(int width, int height) {
            Image image = Image.createImage(width, height);
            Graphics g = image.getGraphics();
            g.setColor(0);
            g.fillRect(0, 0, width, height);
            return image;
        }

        private static PrimitiveArray triangle(int depth, int rgb) {
            PrimitiveArray t = new PrimitiveArray(Primitive.TYPE_TRIANGLE, 1,
                                                  Primitive.COLOR_PER_FACE);
            int[] vertices = {-18, -18, depth, 18, -18, depth, 0, 18, depth};
            System.arraycopy(vertices, 0, t.getVertexArray(), 0, vertices.length);
            t.getColorArray()[0] = rgb;
            return t;
        }

        private void color(String name, Image image, int x, int y, int expected) {
            int[] pixel = new int[1];
            image.getRGB(pixel, 0, 1, x, y, 1, 1);
            int actual = pixel[0] & 0xffffff;
            if (actual != expected) {
                failures++;
                System.out.println("m3d-depth-image FAIL: " + name + "; expected 0x"
                                   + Integer.toHexString(expected) + ", got 0x"
                                   + Integer.toHexString(actual));
            }
        }
    }
}
