/*
 * KDDI profile (KDDIP) com.jblend.graphics.m3d, written from the published KDDI Profile
 * Javadoc (Rev 3.00.00); public signatures and constant values match the Phase 3 class
 * library. Part of micromidp, GPL-2.0-only.
 */
package com.jblend.graphics.m3d;

/**
 * Implemented by javax.microedition.lcdui.Graphics in KDDIP builds, so an application
 * casts its Graphics to this. Drawing goes to the Graphics' target.
 */
public interface Graphics3D {
    void setRenderContext(RenderContext3D render);
    void drawFigure(Figure figure, boolean update);
    void drawPrimitive(PrimitiveArray primitive, boolean update);
    void drawPrimitive(Primitive[] primitive, boolean update);
    void drawPointSprite(PointSpriteArray sprite, boolean update);
    void drawPointSprite(PointSprite[] sprite, boolean update);
    void drawCommandList(CommandList command, boolean update);
    void flush();
}
