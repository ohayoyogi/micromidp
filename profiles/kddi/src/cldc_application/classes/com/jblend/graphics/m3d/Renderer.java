/*
 * KDDI profile (KDDIP) com.jblend.graphics.m3d: the renderer behind Graphics3D.
 * Part of micromidp, GPL-2.0-only.
 */
package com.jblend.graphics.m3d;

import javax.microedition.lcdui.Graphics;

import com.sun.midp.lcdui.Graphics3DBridge;

/**
 * Draws through native code (kddip_m3d.c), which parses the object's data, poses it and
 * rasterises it into the Graphics' target with javacall/implementation/soft3d.
 *
 * Objects are drawn when the call is made, with or without update; what update and
 * flush() decide is when the depth buffer starts over. The engine instead holds deferred
 * objects until flush() and sorts them there, so 2D drawing done between a deferred draw
 * and flush() ends up under the 3D here rather than over it.
 */
final class Renderer extends Graphics3DBridge {
    /* Layout of the int[] handed to native code. Keep in step with kddip_m3d.c. */
    static final int P_PROJ = 0, P_NEAR = 1, P_FAR = 2, P_A = 3, P_B = 4;
    static final int P_CX = 5, P_CY = 6, P_CLIP = 7;             /* x, y, w, h */
    static final int P_CTX_FLAGS = 11;
    static final int P_AMBIENT = 12, P_DIFFUSE = 13, P_LIGHT = 14; /* x, y, z */
    static final int P_TOON = 17;                                  /* threshold, high, low */
    static final int P_VIEW = 20;                                  /* 12 */
    static final int P_MODEL = 32;                                 /* 12 */
    static final int P_OBJ_FLAGS = 44, P_BLEND = 45;
    static final int P_PATTERN = 46, P_ACTION = 47, P_FRAME = 48;
    static final int P_TYPE = 49, P_COUNT = 50, P_PARAM = 51;
    static final int P_SIZE = 52;

    static final int CTX_LIGHTING = 1, CTX_SPHERE = 2, CTX_TOON = 4, CTX_TRANSPARENT = 8;
    static final int OBJ_LIGHTING = 1, OBJ_SPHERE = 2, OBJ_COLOR_KEY = 4,
                     OBJ_LIGHTING_SET = 8, OBJ_BLEND_SET = 16;

    static {
        install(new Renderer());
    }

    /** A depth pass is open: further draws share the depth buffer until it closes. */
    private boolean open;
    private final int[] p = new int[P_SIZE];

    private Renderer() {
    }

    public void draw(Graphics g, Object context, Object o, int kind, boolean update) {
        if (o == null) {
            throw new NullPointerException();
        }
        if (!(context instanceof RenderContext3D)) {
            return;     /* no renderer registered: nothing can be drawn */
        }
        RenderContext3D ctx = (RenderContext3D) context;
        if (ctx.camera == null) {
            return;
        }
        synchronized (this) {
            if (!open) {
                nBegin(g);
                open = true;
            }
            setContext(ctx);
            switch (kind) {
            case FIGURE:
                drawFigure(g, (Figure) o);
                break;
            case PRIMITIVE_ARRAY:
                drawPrimitives(g, (PrimitiveArray) o);
                break;
            case PRIMITIVES:
                drawPrimitives(g, new PrimitiveArray((Primitive[]) o));
                break;
            default:
                /* Point sprites and command lists are not drawn yet. */
                break;
            }
            if (update) {
                open = false;
            }
        }
    }

    public void flush(Graphics g, Object context) {
        synchronized (this) {
            open = false;
        }
    }

    private void setContext(RenderContext3D c) {
        Camera cam = c.camera;
        p[P_PROJ] = cam.projection;
        p[P_NEAR] = cam.near;
        p[P_FAR] = cam.far;
        p[P_A] = cam.a;
        p[P_B] = cam.b;
        p[P_CX] = c.centerX;
        p[P_CY] = c.centerY;
        p[P_CLIP] = c.clipX;
        p[P_CLIP + 1] = c.clipY;
        p[P_CLIP + 2] = c.clipW;
        p[P_CLIP + 3] = c.clipH;
        p[P_CTX_FLAGS] = (c.lighting ? CTX_LIGHTING : 0) | (c.sphereMap ? CTX_SPHERE : 0)
                       | (c.toonShading ? CTX_TOON : 0) | (c.transparent ? CTX_TRANSPARENT : 0);
        Lights l = c.light;
        p[P_AMBIENT] = l == null ? 4096 : l.ambient;
        p[P_DIFFUSE] = l == null ? 0 : l.intensity;
        p[P_LIGHT] = l == null ? 0 : l.dx;
        p[P_LIGHT + 1] = l == null ? 0 : l.dy;
        p[P_LIGHT + 2] = l == null ? 0 : l.dz;
        p[P_TOON] = c.toonThreshold;
        p[P_TOON + 1] = c.toonHigh;
        p[P_TOON + 2] = c.toonLow;
        System.arraycopy(cam.view, 0, p, P_VIEW, 12);
    }

    private void setObject(ObjectBase o) {
        if (o.transform != null) {
            System.arraycopy(o.transform, 0, p, P_MODEL, 12);
        } else {
            for (int i = 0; i < 12; i++) {
                p[P_MODEL + i] = (i % 5 == 0) ? 4096 : 0;
            }
        }
        p[P_OBJ_FLAGS] = (o.lighting ? OBJ_LIGHTING : 0) | (o.sphereMap ? OBJ_SPHERE : 0)
                       | (o.colorKey ? OBJ_COLOR_KEY : 0) | (o.lightingSet ? OBJ_LIGHTING_SET : 0)
                       | (o.blendModeSet ? OBJ_BLEND_SET : 0);
        p[P_BLEND] = o.blendMode;
    }

    private static Object[] textureData(ObjectBase o) {
        Texture[] t = o.textures;
        if (t == null) {
            return null;
        }
        Object[] d = new Object[t.length];
        for (int i = 0; i < t.length; i++) {
            d[i] = t[i].data;
        }
        return d;
    }

    private void drawFigure(Graphics g, Figure f) {
        setObject(f);
        p[P_PATTERN] = f.pattern;
        p[P_ACTION] = f.actionIndex;
        p[P_FRAME] = f.actionFrame;
        nRender(g, p, f.data, f.actions == null ? null : f.actions.data, textureData(f),
                null, null, null, null);
    }

    private void drawPrimitives(Graphics g, PrimitiveArray a) {
        setObject(a);
        p[P_TYPE] = a.type;
        p[P_COUNT] = a.num;
        p[P_PARAM] = a.param;
        nRender(g, p, null, null, textureData(a), a.vertex, a.normal, a.color, a.texCoord);
    }

    /** Clears the depth buffer for g's target. */
    private static native void nBegin(Graphics g);

    /** Draws a figure (fig non-null) or a primitive array (vertex non-null) into g. */
    private static native void nRender(Graphics g, int[] params, byte[] fig, byte[] act,
                                       Object[] textures, int[] vertex, int[] normal,
                                       int[] color, int[] texCoord);
}
