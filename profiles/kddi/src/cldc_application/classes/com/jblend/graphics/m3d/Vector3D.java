/*
 * KDDI profile (KDDIP) com.jblend.graphics.m3d, written from the published KDDI Profile
 * Javadoc (Rev 3.00.00); public signatures and constant values match the Phase 3 class
 * library. Part of micromidp, GPL-2.0-only.
 */
package com.jblend.graphics.m3d;

/** A vector in fixed point (4096 = 1.0). Unit vectors have length 4096. */
public class Vector3D extends Point3D {
    public Vector3D() {
    }

    public Vector3D(int x, int y, int z) {
        super(x, y, z);
    }

    Vector3D(Point3D p) {
        super(p.x, p.y, p.z);
    }

    /** The vector from a to b. */
    public Vector3D(Point3D a, Point3D b) {
        super(b.x - a.x, b.y - a.y, b.z - a.z);
    }

    /** Scales this vector to length 4096. A zero vector is left as it is. */
    public void normalize() {
        long sq = (long) x * x + (long) y * y + (long) z * z;
        int len = Fixed.isqrt(sq);
        if (len == 0) {
            return;
        }
        x = (int) (((long) x << 12) / len);
        y = (int) (((long) y << 12) / len);
        z = (int) (((long) z << 12) / len);
    }

    /** The dot product in fixed point: two unit vectors give 4096 when parallel. */
    public int dot(Vector3D v) {
        return dot(this, v);
    }

    public static int dot(Vector3D a, Vector3D b) {
        return (int) (((long) a.x * b.x + (long) a.y * b.y + (long) a.z * b.z) >> 12);
    }

    /** this = this x v. */
    public void cross(Vector3D v) {
        cross(this, v);
    }

    /** this = a x b, in fixed point. */
    public void cross(Vector3D a, Vector3D b) {
        int cx = (int) (((long) a.y * b.z - (long) a.z * b.y) >> 12);
        int cy = (int) (((long) a.z * b.x - (long) a.x * b.z) >> 12);
        int cz = (int) (((long) a.x * b.y - (long) a.y * b.x) >> 12);
        x = cx;
        y = cy;
        z = cz;
    }
}
