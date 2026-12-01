/*
 * KDDI profile (KDDIP) com.jblend.graphics.m3d, written from the published KDDI Profile
 * Javadoc (Rev 3.00.00); public signatures and constant values match the Phase 3 class
 * library. Part of micromidp, GPL-2.0-only.
 */
package com.jblend.graphics.m3d;

/** A screen-aligned textured rectangle at a 3D point. Kept, not yet drawn. */
public class PointSprite extends ObjectBase {
    public static final int ENABLE_SCREEN_SIZE = 1;
    public static final int DISABLE_PERSPECTIVE = 2;

    final Point3D vertex;
    final TexCoord[] texCoord;
    int width, height, angle, param;

    public PointSprite() {
        vertex = new Point3D();
        texCoord = new TexCoord[] { new TexCoord(), new TexCoord() };
    }

    private PointSprite(PointSprite p) {
        vertex = p.vertex;
        texCoord = p.texCoord;
        width = p.width;
        height = p.height;
        angle = p.angle;
        param = p.param;
        copyFrom(p);
    }

    public ObjectBase duplicate() { return new PointSprite(this); }
    public Point3D getVertex() { return vertex; }
    public TexCoord[] getTexCoord() { return texCoord; }
    public int getWidth() { return width; }
    public int getHeight() { return height; }
    public void setSize(int w, int h) { width = w; height = h; }
    public int getAngle() { return angle; }
    public void setAngle(int a) { angle = a; }
    public int getParam() { return param; }
    public void setParam(int p) { param = p; }
}
