/*
 * KDDI profile (KDDIP) com.jblend.graphics.m3d, written from the published KDDI Profile
 * Javadoc (Rev 3.00.00); public signatures and constant values match the Phase 3 class
 * library. Part of micromidp, GPL-2.0-only.
 */
package com.jblend.graphics.m3d;

/** Ambient light and one directional light; intensities in fixed point (4096 = 1.0). */
public class Lights {
    int ambient;
    int dx, dy, dz;
    int intensity;

    public Lights() {
    }

    public void setAmbientLight(int intensity) {
        if (intensity < 0 || intensity > 4096) {
            throw new IllegalArgumentException();
        }
        ambient = intensity;
    }

    public void setDirectionLight(Vector3D direction, int intensity) {
        if (direction == null) {
            throw new NullPointerException();
        }
        if (intensity < 0 || intensity > 4096) {
            throw new IllegalArgumentException();
        }
        dx = direction.x;
        dy = direction.y;
        dz = direction.z;
        this.intensity = intensity;
    }
}
