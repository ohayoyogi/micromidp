/*
 * KDDI profile (KDDIP) com.jblend.graphics.m3d, written from the published KDDI Profile
 * Javadoc (Rev 3.00.00); public signatures and constant values match the Phase 3 class
 * library. Part of micromidp, GPL-2.0-only.
 */
package com.jblend.graphics.m3d;

/** What every drawable object has: placement, textures and drawing attributes. */
public abstract class ObjectBase {
    public static final int BLEND_NORMAL = 0;
    public static final int BLEND_HALF = 32;
    public static final int BLEND_ADD = 64;
    public static final int BLEND_SUB = 96;

    /** Model to world. Null means the identity (model and world coincide). */
    int[] transform;
    Texture[] textures;
    boolean lighting;
    boolean sphereMap;
    boolean colorKey;
    int blendMode = BLEND_NORMAL;
    // Figures inherit their MBAC material until the caller explicitly overrides it.
    boolean lightingSet, blendModeSet;

    ObjectBase() {
    }

    /** Copies the attributes of another object into this one; the data stays shared. */
    void copyFrom(ObjectBase o) {
        /* Not clone(): CLDC's Object has none, and the romizer fails on an array's. */
        if (o.transform == null) {
            transform = null;
        } else {
            transform = new int[12];
            System.arraycopy(o.transform, 0, transform, 0, 12);
        }
        textures = o.textures;
        lighting = o.lighting;
        sphereMap = o.sphereMap;
        colorKey = o.colorKey;
        blendMode = o.blendMode;
        lightingSet = o.lightingSet;
        blendModeSet = o.blendModeSet;
    }

    public void setLighting(boolean enable) {
        lighting = enable;
        lightingSet = true;
    }

    public void setSphereMap(boolean enable) {
        sphereMap = enable;
    }

    public void setColorKey(boolean enable) {
        colorKey = enable;
    }

    public void setBlendMode(int param) {
        if (param != BLEND_NORMAL && param != BLEND_HALF && param != BLEND_ADD
                && param != BLEND_SUB) {
            throw new IllegalArgumentException();
        }
        blendMode = param;
        blendModeSet = true;
    }

    /** Overridden by every concrete class; the base has nothing to copy into. */
    public ObjectBase duplicate() {
        return null;
    }

    /** Takes a copy of t, so later changes to t need another call. */
    public void setTransform(AffineTrans3D t) {
        if (t == null) {
            transform = null;
            return;
        }
        if (transform == null) {
            transform = new int[12];
        }
        System.arraycopy(t.m, 0, transform, 0, 12);
    }

    public AffineTrans3D getTransform() {
        AffineTrans3D t = new AffineTrans3D();
        if (transform != null) {
            System.arraycopy(transform, 0, t.m, 0, 12);
        }
        return t;
    }

    public void setTexture(Texture texture) {
        if (texture == null) {
            textures = null;
            return;
        }
        if (texture.sphere) {
            throw new IllegalArgumentException();
        }
        textures = new Texture[] { texture };
    }

    public void setTexture(Texture[] t) {
        if (t == null) {
            textures = null;
            return;
        }
        Texture[] copy = new Texture[t.length];
        for (int i = 0; i < t.length; i++) {
            if (t[i] == null) {
                throw new NullPointerException();
            }
            if (t[i].sphere) {
                throw new IllegalArgumentException();
            }
            copy[i] = t[i];
        }
        textures = copy;
    }

    public Texture[] getTexture() {
        return textures;
    }
}
