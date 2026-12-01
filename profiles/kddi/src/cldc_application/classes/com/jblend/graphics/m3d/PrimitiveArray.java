/*
 * KDDI profile (KDDIP) com.jblend.graphics.m3d, written from the published KDDI Profile
 * Javadoc (Rev 3.00.00); public signatures and constant values match the Phase 3 class
 * library. Part of micromidp, GPL-2.0-only.
 */
package com.jblend.graphics.m3d;

/**
 * Up to 255 primitives of one type, kept as flat int arrays the application fills in:
 * vertices (x, y, z per vertex), normals (per face or per vertex), colours (0xRRGGBB per
 * face or per vertex) and texture coordinates (u, v per vertex).
 */
public class PrimitiveArray extends ObjectBase {
    final int type;
    final int num;
    final int param;
    final int[] vertex;
    final int[] normal;
    final int[] color;
    final int[] texCoord;

    public PrimitiveArray(int type, int num, int param) {
        Primitive.check(type, param);
        if (num < 0 || num > 255) {
            throw new IllegalArgumentException();
        }
        this.type = type;
        this.num = num;
        this.param = param;
        int n = type;
        vertex = new int[num * n * 3];
        normal = (param & Primitive.NORMAL_PER_VERTEX) != 0 ? new int[num * n * 3]
               : (param & Primitive.NORMAL_PER_FACE) != 0 ? new int[num * 3] : null;
        color = (param & Primitive.COLOR_PER_FACE) != 0 ? new int[num]
              : (param & Primitive.COLOR_PER_VERTEX) != 0 ? new int[num * n] : null;
        texCoord = (param & Primitive.TEXCOORD_PER_VERTEX) != 0 ? new int[num * n * 2] : null;
    }

    /** The first element's placement and textures apply to the whole set. */
    public PrimitiveArray(Primitive[] p) {
        this(p.length == 0 ? 0 : first(p).type, p.length, p.length == 0 ? 0 : first(p).param);
        if (p.length > 0) {
            copyFrom(p[0]);
        }
        for (int i = 0; i < p.length; i++) {
            Primitive q = p[i];
            if (q == null) throw new NullPointerException();
            if (q.type != type || q.param != param) throw new IllegalArgumentException();
            int n = type;
            for (int k = 0; k < n; k++) {
                vertex[(i * n + k) * 3] = q.vertex[k].x;
                vertex[(i * n + k) * 3 + 1] = q.vertex[k].y;
                vertex[(i * n + k) * 3 + 2] = q.vertex[k].z;
                if (texCoord != null) {
                    texCoord[(i * n + k) * 2] = q.texCoord[k].u;
                    texCoord[(i * n + k) * 2 + 1] = q.texCoord[k].v;
                }
            }
            if (normal != null) {
                for (int k = 0; k < q.normal.length; k++) {
                    int at = (i * q.normal.length + k) * 3;
                    normal[at] = q.normal[k].x;
                    normal[at + 1] = q.normal[k].y;
                    normal[at + 2] = q.normal[k].z;
                }
            }
            if (color != null) {
                System.arraycopy(q.color, 0, color, i * q.color.length, q.color.length);
            }
        }
    }

    private static Primitive first(Primitive[] p) {
        if (p[0] == null) throw new NullPointerException();
        return p[0];
    }

    private PrimitiveArray(PrimitiveArray p) {
        type = p.type;
        num = p.num;
        param = p.param;
        vertex = p.vertex;
        normal = p.normal;
        color = p.color;
        texCoord = p.texCoord;
        copyFrom(p);
    }

    public ObjectBase duplicate() {
        return new PrimitiveArray(this);
    }

    public int getType() { return type; }
    public int numPrimitive() { return num; }
    public int getParam() { return param; }
    public int[] getVertexArray() { return vertex; }
    public int[] getNormalArray() { return normal; }
    public int[] getColorArray() { return color; }
    public int[] getTexCoordArray() { return texCoord; }
}
