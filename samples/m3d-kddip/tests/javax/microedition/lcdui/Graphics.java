// SPDX-License-Identifier: MIT
package javax.microedition.lcdui;

/** A host-only LCDUI seam. This file must not be compiled into a MIDlet. */
public abstract class Graphics {
    public abstract void setColor(int rgb);
    public abstract void fillRect(int x, int y, int width, int height);
    public abstract void drawLine(int x, int y, int xx, int yy);
    public abstract int getTranslateX();
    public abstract int getTranslateY();
}
