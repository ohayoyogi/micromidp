/*
 * KDDI profile (KDDIP) com.jblend.graphics.m3d, written from the published KDDI Profile
 * Javadoc (Rev 3.00.00); public signatures and constant values match the Phase 3 class
 * library. Part of micromidp, GPL-2.0-only.
 */
package com.jblend.graphics.m3d;

/** Up to 255 point sprites as flat arrays. Kept, not yet drawn. */
public class PointSpriteArray extends ObjectBase {
    final int num;
    final int[] vertex;
    final int[] params;

    public PointSpriteArray(int num) {
        if (num < 0 || num > 255) {
            throw new IllegalArgumentException();
        }
        this.num = num;
        vertex = new int[num * 3];
        /* per sprite: width, height, angle, param, u0, v0, u1, v1 */
        params = new int[num * 8];
    }

    public PointSpriteArray(PointSprite[] s) {
        this(s.length);
        for (int i = 0; i < s.length; i++) {
            PointSprite p = s[i];
            if (p == null) throw new NullPointerException();
            vertex[i * 3] = p.vertex.x;
            vertex[i * 3 + 1] = p.vertex.y;
            vertex[i * 3 + 2] = p.vertex.z;
            params[i * 8] = p.width;
            params[i * 8 + 1] = p.height;
            params[i * 8 + 2] = p.angle;
            params[i * 8 + 3] = p.param;
            params[i * 8 + 4] = p.texCoord[0].u;
            params[i * 8 + 5] = p.texCoord[0].v;
            params[i * 8 + 6] = p.texCoord[1].u;
            params[i * 8 + 7] = p.texCoord[1].v;
        }
        if (s.length > 0) copyFrom(s[0]);
    }

    private PointSpriteArray(PointSpriteArray p) {
        num = p.num;
        vertex = p.vertex;
        params = p.params;
        copyFrom(p);
    }

    public ObjectBase duplicate() { return new PointSpriteArray(this); }
    public int numPointSprite() { return num; }
    public int[] getVertexArray() { return vertex; }
    public int[] getParamArray() { return params; }
}
