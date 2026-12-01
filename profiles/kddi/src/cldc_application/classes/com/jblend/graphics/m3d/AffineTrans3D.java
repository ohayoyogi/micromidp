/*
 * KDDI profile (KDDIP) com.jblend.graphics.m3d, written from the published KDDI Profile
 * Javadoc (Rev 3.00.00); public signatures and constant values match the Phase 3 class
 * library. Part of micromidp, GPL-2.0-only.
 */
package com.jblend.graphics.m3d;

/**
 * A 3x4 affine matrix, row-major: a00 a01 a02 a03 / a10 ... / a20 ... a23. The 3x3 part
 * is fixed point (4096 = 1.0); the last column is the translation in model units.
 *
 * The Javadoc says multiply(t) is this x t. The methods that "add" a rotation, scale or
 * translation are taken to do the same, applying the new operation on the right (in the
 * matrix's own space). That reading is inferred, not documented.
 */
public class AffineTrans3D {
    final int[] m = new int[12];

    public AffineTrans3D() {
        setIdentity();
    }

    public AffineTrans3D(int[] array) {
        set(array);
    }

    public AffineTrans3D(int a00, int a01, int a02, int a03, int a10, int a11, int a12,
                         int a13, int a20, int a21, int a22, int a23) {
        set(a00, a01, a02, a03, a10, a11, a12, a13, a20, a21, a22, a23);
    }

    public int[] get() {
        int[] r = new int[12];
        System.arraycopy(m, 0, r, 0, 12);
        return r;
    }

    public void set(int[] array) {
        if (array.length != 12) {
            throw new IllegalArgumentException();
        }
        System.arraycopy(array, 0, m, 0, 12);
    }

    public void set(int a00, int a01, int a02, int a03, int a10, int a11, int a12, int a13,
                    int a20, int a21, int a22, int a23) {
        m[0] = a00; m[1] = a01; m[2] = a02; m[3] = a03;
        m[4] = a10; m[5] = a11; m[6] = a12; m[7] = a13;
        m[8] = a20; m[9] = a21; m[10] = a22; m[11] = a23;
    }

    public void setIdentity() {
        set(4096, 0, 0, 0, 0, 4096, 0, 0, 0, 0, 4096, 0);
    }

    public void multiply(AffineTrans3D t) {
        multiply(this, t);
    }

    /** this = t1 x t2. Either may be this. */
    public void multiply(AffineTrans3D t1, AffineTrans3D t2) {
        mul(m, t1.m, t2.m);
    }

    static void mul(int[] out, int[] a, int[] b) {
        int[] r = new int[12];
        for (int i = 0; i < 3; i++) {
            int a0 = a[i * 4], a1 = a[i * 4 + 1], a2 = a[i * 4 + 2];
            for (int j = 0; j < 3; j++) {
                r[i * 4 + j] = (int) (((long) a0 * b[j] + (long) a1 * b[4 + j]
                                       + (long) a2 * b[8 + j]) >> 12);
            }
            r[i * 4 + 3] = (int) (((long) a0 * b[3] + (long) a1 * b[7] + (long) a2 * b[11]) >> 12)
                         + a[i * 4 + 3];
        }
        System.arraycopy(r, 0, out, 0, 12);
    }

    /** Rotation about a unit axis, counter-clockwise, by angle (4096 to a turn). */
    static void rotation(int[] out, Vector3D axis, int angle) {
        Vector3D n = new Vector3D(axis.x, axis.y, axis.z);
        n.normalize();
        long x = n.x, y = n.y, z = n.z;
        long c = Fixed.cos(angle), s = Fixed.sin(angle), k = 4096 - c;
        out[0] = (int) ((x * x >> 12) * k >> 12) + (int) c;
        out[1] = (int) ((x * y >> 12) * k >> 12) - (int) (z * s >> 12);
        out[2] = (int) ((x * z >> 12) * k >> 12) + (int) (y * s >> 12);
        out[4] = (int) ((y * x >> 12) * k >> 12) + (int) (z * s >> 12);
        out[5] = (int) ((y * y >> 12) * k >> 12) + (int) c;
        out[6] = (int) ((y * z >> 12) * k >> 12) - (int) (x * s >> 12);
        out[8] = (int) ((z * x >> 12) * k >> 12) - (int) (y * s >> 12);
        out[9] = (int) ((z * y >> 12) * k >> 12) + (int) (x * s >> 12);
        out[10] = (int) ((z * z >> 12) * k >> 12) + (int) c;
    }

    public void rotate(Vector3D axis, int angle) {
        int[] r = new int[12];
        rotation(r, axis, angle);
        mul(m, m, r);
    }

    /** Rotation about an axis through pos: translate(pos) x rotate x translate(-pos). */
    public void rotate(Vector3D axis, Point3D pos, int angle) {
        translate(pos.x, pos.y, pos.z);
        rotate(axis, angle);
        translate(-pos.x, -pos.y, -pos.z);
    }

    public void scale(int s) {
        scale(s, s, s);
    }

    public void scale(int sx, int sy, int sz) {
        int[] r = { sx, 0, 0, 0, 0, sy, 0, 0, 0, 0, sz, 0 };
        mul(m, m, r);
    }

    public void translate(int tx, int ty, int tz) {
        int[] r = { 4096, 0, 0, tx, 0, 4096, 0, ty, 0, 0, 4096, tz };
        mul(m, m, r);
    }

    /** Sets the 3x3 part to a rotation; the translation is kept. */
    public void setRotation(Vector3D axis, int angle) {
        rotation(m, axis, angle);
    }

    public void setScale(int s) {
        setScale(s, s, s);
    }

    /** Sets the 3x3 part to a scale; the translation is kept. */
    public void setScale(int sx, int sy, int sz) {
        m[0] = sx; m[1] = 0; m[2] = 0;
        m[4] = 0; m[5] = sy; m[6] = 0;
        m[8] = 0; m[9] = 0; m[10] = sz;
    }

    /** Sets the translation; the 3x3 part is kept. */
    public void setTranslation(int tx, int ty, int tz) {
        m[3] = tx;
        m[7] = ty;
        m[11] = tz;
    }

    public Point3D transform(Point3D p) {
        long x = p.x, y = p.y, z = p.z;
        return new Point3D((int) ((m[0] * x + m[1] * y + m[2] * z) >> 12) + m[3],
                           (int) ((m[4] * x + m[5] * y + m[6] * z) >> 12) + m[7],
                           (int) ((m[8] * x + m[9] * y + m[10] * z) >> 12) + m[11]);
    }

    /**
     * A view transform: the eye at position, +z along look, and -y along up, which makes
     * the view right-handed with y pointing down as the engine's screen does.
     */
    public void lookAt(Point3D position, Vector3D look, Vector3D up) {
        Vector3D z = new Vector3D(look.x, look.y, look.z);
        Vector3D u = new Vector3D(up.x, up.y, up.z);
        Vector3D x = new Vector3D();
        Vector3D y = new Vector3D();
        z.normalize();
        u.normalize();
        if ((z.x | z.y | z.z) == 0 || (u.x | u.y | u.z) == 0) {
            throw new IllegalArgumentException();
        }
        x.cross(z, u);              /* x = y x z with y = -up */
        if ((x.x | x.y | x.z) == 0) {
            throw new IllegalArgumentException();
        }
        x.normalize();
        y.cross(z, x);
        y.normalize();
        m[0] = x.x; m[1] = x.y; m[2] = x.z;
        m[4] = y.x; m[5] = y.y; m[6] = y.z;
        m[8] = z.x; m[9] = z.y; m[10] = z.z;
        m[3] = m[7] = m[11] = 0;
        Point3D t = transform(position);
        m[3] = -t.x;
        m[7] = -t.y;
        m[11] = -t.z;
    }
}
