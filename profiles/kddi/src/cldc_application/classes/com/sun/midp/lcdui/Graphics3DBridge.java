/*
 * The way javax.microedition.lcdui.Graphics reaches the KDDI profile's 3D renderer
 * (com.jblend.graphics.m3d) without either package exposing anything public to
 * applications. Part of micromidp, GPL-2.0-only.
 *
 * com.sun.midp.lcdui is a hidden package. The renderer, a package-private class of
 * com.jblend.graphics.m3d, installs itself here when it is first loaded.
 */
package com.sun.midp.lcdui;

import javax.microedition.lcdui.Graphics;

public abstract class Graphics3DBridge {
    /* Kinds of object handed to draw(). */
    public static final int FIGURE = 0;
    public static final int PRIMITIVE_ARRAY = 1;
    public static final int PRIMITIVES = 2;
    public static final int POINT_SPRITE_ARRAY = 3;
    public static final int POINT_SPRITES = 4;
    public static final int COMMAND_LIST = 5;

    private static Graphics3DBridge impl;

    protected static void install(Graphics3DBridge b) {
        impl = b;
    }

    public static Graphics3DBridge get() {
        if (impl == null) {
            try {
                Class.forName("com.jblend.graphics.m3d.Renderer");
            } catch (ClassNotFoundException e) {
                throw new IllegalStateException();
            }
        }
        return impl;
    }

    /** The target is the actual backing Image, or null for the system screen. */
    public abstract void draw(Graphics g, Object target, Object context, Object object,
                              int kind, boolean update);

    public abstract void flush(Object target);
}
