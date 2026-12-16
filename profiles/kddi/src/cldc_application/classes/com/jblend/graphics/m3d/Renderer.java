/*
 * KDDI profile (KDDIP) com.jblend.graphics.m3d: the renderer behind Graphics3D.
 * Part of micromidp, GPL-2.0-only.
 */
package com.jblend.graphics.m3d;

import java.lang.ref.WeakReference;
import java.util.Vector;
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

    /*
     * microMIDP: the target build selects the depth policy on the first draw.
     * Only Linux allocates a per-Image pass list and Java depth buffers.
     */
    private boolean depthPolicyKnown;
    private Vector passes;
    private short[] spareDepth;
    private boolean legacyOpen;
    private final int[] p = new int[P_SIZE];

    private static final class DepthPass {
        final WeakReference image;
        final long extent;
        final short[] depth;

        DepthPass(Object target, long extent, short[] depth) {
            image = target == null ? null : new WeakReference(target);
            this.extent = extent;
            this.depth = depth;
        }
    }

    private DepthPass findPass(Object target) {
        DepthPass found = null;
        for (int i = passes.size() - 1; i >= 0; i--) {
            DepthPass pass = (DepthPass) passes.elementAt(i);
            if (pass.image == null) {
                if (target == null) found = pass;
            } else {
                Object image = pass.image.get();
                if (image == null) {
                    passes.removeElementAt(i);
                } else if (image == target) {
                    found = pass;
                }
            }
        }
        return found;
    }

    private void closePass(DepthPass pass) {
        if (pass != null) {
            passes.removeElement(pass);
            spareDepth = pass.depth;
        }
    }

    private DepthPass beginPass(Object target, long extent, DepthPass pass) {
        if (pass != null && pass.extent == extent) return pass;
        closePass(pass);  // The framebuffer may have resized since the previous draw.
        int pixels = (int) ((extent >>> 32) * (int) extent);
        short[] depth = spareDepth;
        spareDepth = null;
        if (depth == null || depth.length != pixels) depth = new short[pixels];
        nClearDepth(depth);
        pass = new DepthPass(target, extent, depth);
        passes.addElement(pass);
        return pass;
    }

    private Renderer() {
    }

    public void draw(Graphics g, Object target, Object context, Object o, int kind,
                     boolean update) {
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
            if (!depthPolicyKnown) {
                if (nUseJavaDepth()) passes = new Vector();
                depthPolicyKnown = true;
            }
            if (passes == null) {
                // Preserve the non-Linux global native pass and its original boundaries.
                if (!legacyOpen) {
                    nBegin(g);
                    legacyOpen = true;
                }
                drawObject(g, ctx, o, kind, null);
                if (update) legacyOpen = false;
                return;
            }

            DepthPass pass = findPass(target);
            if (kind != FIGURE && kind != PRIMITIVE_ARRAY && kind != PRIMITIVES) {
                // Point sprites and command lists are not drawn yet.
                if (update) closePass(pass);
                return;
            }
            long extent = nTargetExtent(g);
            if (extent == 0) {
                closePass(pass);
                return;
            }
            pass = beginPass(target, extent, pass);
            try {
                drawObject(g, ctx, o, kind, pass);
            } finally {
                if (update) closePass(pass);
            }
        }
    }

    private void drawObject(Graphics g, RenderContext3D ctx, Object o, int kind, DepthPass pass) {
        setContext(ctx);
        switch (kind) {
        case FIGURE:
            drawFigure(g, (Figure) o, pass);
            break;
        case PRIMITIVE_ARRAY:
            drawPrimitives(g, (PrimitiveArray) o, pass);
            break;
        case PRIMITIVES:
            drawPrimitives(g, new PrimitiveArray((Primitive[]) o), pass);
            break;
        default:
            // Point sprites and command lists are not drawn yet.
            break;
        }
    }

    public void flush(Object target) {
        synchronized (this) {
            if (passes == null) {
                legacyOpen = false;
            } else {
                closePass(findPass(target));
            }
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

    private void drawFigure(Graphics g, Figure f, DepthPass pass) {
        setObject(f);
        p[P_PATTERN] = f.pattern;
        p[P_ACTION] = f.actionIndex;
        p[P_FRAME] = f.actionFrame;
        nRender(g, p, f.data, f.actions == null ? null : f.actions.data, textureData(f),
                null, null, null, null, pass == null ? null : pass.depth,
                pass == null ? 0L : pass.extent);
    }

    private void drawPrimitives(Graphics g, PrimitiveArray a, DepthPass pass) {
        setObject(a);
        p[P_TYPE] = a.type;
        p[P_COUNT] = a.num;
        p[P_PARAM] = a.param;
        nRender(g, p, null, null, textureData(a), a.vertex, a.normal, a.color, a.texCoord,
                pass == null ? null : pass.depth, pass == null ? 0L : pass.extent);
    }

    private static native boolean nUseJavaDepth();

    /** Clears the original native depth buffer on non-Linux targets. */
    private static native void nBegin(Graphics g);

    /** Actual framebuffer width and height, packed as two ints, or zero if unavailable. */
    private static native long nTargetExtent(Graphics g);

    private static native void nClearDepth(short[] depth);

    /** Draws a figure (fig non-null) or a primitive array (vertex non-null) into g. */
    private static native void nRender(Graphics g, int[] params, byte[] fig, byte[] act,
                                       Object[] textures, int[] vertex, int[] normal,
                                       int[] color, int[] texCoord, short[] depth, long extent);
}
