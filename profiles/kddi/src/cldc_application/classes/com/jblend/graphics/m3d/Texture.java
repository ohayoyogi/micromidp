/*
 * KDDI profile (KDDIP) com.jblend.graphics.m3d, written from the published KDDI Profile
 * Javadoc (Rev 3.00.00); public signatures and constant values match the Phase 3 class
 * library. Part of micromidp, GPL-2.0-only.
 */
package com.jblend.graphics.m3d;

/**
 * A texture: an uncompressed 8-bit BMP. Model textures are mapped by the polygons'
 * coordinates; sphere textures are environment maps.
 */
public class Texture {
    final byte[] data;
    final boolean sphere;

    public Texture(byte[] data, boolean isSphere) {
        if (data == null) {
            throw new NullPointerException();
        }
        if (data.length < 54 || data[0] != 'B' || data[1] != 'M') {
            throw new IllegalArgumentException();
        }
        this.data = data;
        this.sphere = isSphere;
    }

    public Texture(String resource, boolean isSphere) throws java.io.IOException {
        this(Loader.read(resource), isSphere);
    }

    public boolean isSphereTexture() {
        return sphere;
    }
}
