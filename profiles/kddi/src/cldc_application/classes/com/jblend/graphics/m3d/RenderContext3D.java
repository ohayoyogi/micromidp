/*
 * KDDI profile (KDDIP) com.jblend.graphics.m3d, written from the published KDDI Profile
 * Javadoc (Rev 3.00.00); public signatures and constant values match the Phase 3 class
 * library. Part of micromidp, GPL-2.0-only.
 */
package com.jblend.graphics.m3d;

/** Everything a draw call needs besides the object: target layout, camera, light, effects. */
public class RenderContext3D {
    int clipX, clipY, clipW = -1, clipH = -1;   /* clipW < 0: the whole target */
    int centerX, centerY;
    Camera camera;
    Lights light;
    int toonThreshold = 128, toonHigh = 255, toonLow = 128;
    Texture sphereTexture;
    boolean lighting, sphereMap, toonShading, transparent;

    public RenderContext3D() {
    }

    public void setClipRect(int x, int y, int width, int height) {
        if (width < 0 || height < 0) {
            throw new IllegalArgumentException();
        }
        clipX = x;
        clipY = y;
        clipW = width;
        clipH = height;
    }

    public void setScreenCenter(int x, int y) {
        centerX = x;
        centerY = y;
    }

    public void setCamera(Camera camera) {
        this.camera = camera;
    }

    public void setLight(Lights light) {
        this.light = light;
    }

    public void setToonParam(int threshold, int high, int low) {
        if (threshold < 0 || threshold > 255 || high < 0 || high > 255 || low < 0 || low > 255) {
            throw new IllegalArgumentException();
        }
        toonThreshold = threshold;
        toonHigh = high;
        toonLow = low;
    }

    public void setSphereTexture(Texture texture) {
        if (texture != null && !texture.sphere) {
            throw new IllegalArgumentException();
        }
        sphereTexture = texture;
    }

    public void setLighting(boolean e) { lighting = e; }
    public void setSphereMap(boolean e) { sphereMap = e; }
    public void setToonShading(boolean e) { toonShading = e; }
    public void setTransparent(boolean e) { transparent = e; }
    public boolean isLighting() { return lighting; }
    public boolean isSphereMap() { return sphereMap; }
    public boolean isToonShading() { return toonShading; }
    public boolean isTransparent() { return transparent; }
}
