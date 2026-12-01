/*
 * KDDI profile (KDDIP) com.jblend.graphics.m3d, written from the published KDDI Profile
 * Javadoc (Rev 3.00.00); public signatures and constant values match the Phase 3 class
 * library. Part of micromidp, GPL-2.0-only.
 */
package com.jblend.graphics.m3d;

/** One point, line, triangle or quad, with optional normals, colour or texture coordinates. */
public class Primitive extends ObjectBase {
    public static final int TYPE_POINT = 1;
    public static final int TYPE_LINE = 2;
    public static final int TYPE_TRIANGLE = 3;
    public static final int TYPE_QUAD = 4;
    public static final int NORMAL_PER_FACE = 1;
    public static final int NORMAL_PER_VERTEX = 2;
    public static final int COLOR_PER_FACE = 4;
    public static final int COLOR_PER_VERTEX = 8;
    public static final int TEXCOORD_PER_VERTEX = 16;

    final int type;
    final int param;
    final Point3D[] vertex;
    final Vector3D[] normal;
    final int[] color;
    final TexCoord[] texCoord;

    public Primitive(int type, int param) {
        check(type, param);
        this.type = type;
        this.param = param;
        int n = type;   /* a point has 1 vertex, a line 2, a triangle 3, a quad 4 */
        vertex = new Point3D[n];
        for (int i = 0; i < n; i++) vertex[i] = new Point3D();
        int nn = (param & NORMAL_PER_VERTEX) != 0 ? n : (param & NORMAL_PER_FACE) != 0 ? 1 : 0;
        normal = nn == 0 ? null : new Vector3D[nn];
        for (int i = 0; i < nn; i++) normal[i] = new Vector3D();
        color = (param & COLOR_PER_FACE) != 0 ? new int[1]
              : (param & COLOR_PER_VERTEX) != 0 ? new int[n] : null;
        texCoord = (param & TEXCOORD_PER_VERTEX) != 0 ? new TexCoord[n] : null;
        if (texCoord != null) for (int i = 0; i < n; i++) texCoord[i] = new TexCoord();
    }

    private Primitive(Primitive p) {
        type = p.type;
        param = p.param;
        vertex = p.vertex;
        normal = p.normal;
        color = p.color;
        texCoord = p.texCoord;
        copyFrom(p);
    }

    /** Exactly one of colour and texture coordinates; known type and bits only. */
    static void check(int type, int param) {
        int colour = param & (COLOR_PER_FACE | COLOR_PER_VERTEX);
        int tex = param & TEXCOORD_PER_VERTEX;
        if (type < TYPE_POINT || type > TYPE_QUAD
                || (param & ~31) != 0
                || (param & NORMAL_PER_FACE) != 0 && (param & NORMAL_PER_VERTEX) != 0
                || colour == (COLOR_PER_FACE | COLOR_PER_VERTEX)
                || (colour == 0) == (tex == 0)) {
            throw new IllegalArgumentException();
        }
    }

    public ObjectBase duplicate() {
        return new Primitive(this);
    }

    public int getType() { return type; }
    public int getParam() { return param; }
    public Point3D[] getVertex() { return vertex; }
    public Vector3D[] getNormal() { return normal; }
    public int[] getColor() { return color; }
    public TexCoord[] getTexCoord() { return texCoord; }
}
