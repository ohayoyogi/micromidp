/*
 * KDDI profile (KDDIP) com.jblend.graphics.m3d, written from the published KDDI Profile
 * Javadoc (Rev 3.00.00); public signatures and constant values match the Phase 3 class
 * library. Part of micromidp, GPL-2.0-only.
 */
package com.jblend.graphics.m3d;

/**
 * A list of engine commands as ints. The values are the engine's own command words, the
 * same as Mascot Capsule V3's. Kept, not yet drawn.
 */
public class CommandList {
    public static final int PRIMITIVE_POINTS = 16777216;
    public static final int PRIMITIVE_LINES = 33554432;
    public static final int PRIMITIVE_TRIANGLES = 50331648;
    public static final int PRIMITIVE_QUADS = 67108864;
    public static final int POINT_SPRITES = 83886080;
    public static final int NORMAL_NONE = 0;
    public static final int NORMAL_PER_FACE = 512;
    public static final int NORMAL_PER_VERTEX = 768;
    public static final int COLOR_NONE = 0;
    public static final int COLOR_PER_COMMAND = 1024;
    public static final int COLOR_PER_FACE = 2048;
    public static final int COLOR_PER_VERTEX = 3072;
    public static final int TEXTURE_COORD_NONE = 0;
    public static final int TEXTURE_COORD_PER_VERTEX = 12288;
    public static final int POINT_SPRITE_PER_COMMAND = 4096;
    public static final int POINT_SPRITE_PER_VERTEX = 12288;
    public static final int POINT_SPRITE_FLAG_LOCAL_SIZE = 0;
    public static final int POINT_SPRITE_FLAG_PIXEL_SIZE = 1;
    public static final int POINT_SPRITE_FLAG_PERSPECTIVE = 0;
    public static final int POINT_SPRITE_FLAG_NO_PERSPECTIVE = 2;
    public static final int BLEND_NORMAL = 0;
    public static final int BLEND_HALF = 32;
    public static final int BLEND_ADD = 64;
    public static final int BLEND_SUB = 96;
    public static final int COLOR_KEY = 16;
    public static final int LIGHTING = 1;
    public static final int SPHERE_MAP = 2;
    public static final int TOON_SHADER = 4;
    public static final int TRANSPARENT = 8;
    public static final int VERSION_1 = -33554431;
    public static final int END = -2147483648;
    public static final int NOP = -2130706432;
    public static final int ATTRIBUTE = -2097152000;
    public static final int CLIP_RECT = -2080374784;
    public static final int SCREEN_CENTER = -2063597568;
    public static final int TEXTURE_INDEX = -2046820352;
    public static final int VIEW_TRANS_INDEX = -2030043136;
    public static final int PARALLEL_SCALE = -1879048192;
    public static final int PARALLEL_WH = -1862270976;
    public static final int PERSPECTIVE_FOV = -1845493760;
    public static final int PERSPECTIVE_WH = -1828716544;
    public static final int AMBIENT_LIGHT = -1610612736;
    public static final int DIRECTION_LIGHT = -1593835520;
    public static final int TOON_PARAM = -1358954496;

    final int[] list;
    private Texture[] textures;
    private AffineTrans3D[] viewTrans;

    public CommandList(int[] list) {
        if (list == null) {
            throw new NullPointerException();
        }
        this.list = list;
    }

    public void setTexture(Texture[] t) { textures = t; }
    public Texture[] getTexture() { return textures; }
    public void setViewTrans(AffineTrans3D[] t) { viewTrans = t; }
    public AffineTrans3D[] getViewTrans() { return viewTrans; }
}
