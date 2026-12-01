/*
 * KDDI profile (KDDIP) com.jblend.graphics.m3d, written from the published KDDI Profile
 * Javadoc (Rev 3.00.00); public signatures and constant values match the Phase 3 class
 * library. Part of micromidp, GPL-2.0-only.
 */
package com.jblend.graphics.m3d;

/** A texture coordinate, in texels. */
public class TexCoord {
    int u, v;

    public TexCoord() {
    }

    public TexCoord(int u, int v) {
        this.u = u;
        this.v = v;
    }

    public void set(int u, int v) {
        this.u = u;
        this.v = v;
    }

    public int[] get() {
        return new int[] { u, v };
    }

    public int getU() { return u; }
    public int getV() { return v; }
    public void setU(int u) { this.u = u; }
    public void setV(int v) { this.v = v; }
}
