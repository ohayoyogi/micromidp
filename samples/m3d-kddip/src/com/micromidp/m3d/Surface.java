// SPDX-License-Identifier: MIT
package com.micromidp.m3d;

/** Violet Pass drawing vocabulary and 2D HUD lettering, without a Java rasterizer. */
public abstract class Surface {
    public abstract void clear(int rgb);
    public abstract void rect(int x, int y, int w, int h, int rgb);
    public abstract void line(int x, int y, int xx, int yy, int rgb);
    public abstract void perspective(int x, int y, int focal, int near, int far);
    public abstract void triangle(int ax, int ay, int az, int bx, int by, int bz,
                                  int cx, int cy, int cz, int rgb);
    public abstract void quad(int ax, int ay, int az, int bx, int by, int bz,
                              int cx, int cy, int cz, int dx, int dy, int dz, int rgb);

    public void text(String label, int x, int y, int scale, int rgb) {
        for (int i = 0; i < label.length(); i++, x += 6 * scale)
            glyph(label.charAt(i), x, y, scale, rgb);
    }

    private void glyph(char c, int x, int y, int s, int rgb) {
        int idx = GLYPHS.indexOf(c);
        if (idx < 0) return;
        for (int j = 0; j < 7; j++) {
            int bits = FONT[7 * idx + j];
            for (int i = 0; i < 5; i++) {
                if ((bits & (16 >> i)) != 0) rect(x + i*s, y + j*s, s, s, rgb);
            }
        }
    }

    private static final String GLYPHS = "0123456789 ABCDEFGHIJKLMNOPQRSTUVWXYZ.:/+-!<>#*[]%?|='_";
    private static final byte[] FONT = {
        14, 17, 19, 21, 25, 17, 14, // 0
        4, 12, 4, 4, 4, 4, 14, // 1
        30, 1, 1, 14, 16, 16, 31, // 2
        30, 1, 1, 14, 1, 1, 30, // 3
        2, 6, 10, 18, 31, 2, 2, // 4
        31, 16, 16, 30, 1, 1, 30, // 5
        14, 16, 16, 30, 17, 17, 14, // 6
        31, 1, 2, 4, 4, 8, 8, // 7
        14, 17, 17, 14, 17, 17, 14, // 8
        14, 17, 17, 15, 1, 1, 14, // 9
        0, 0, 0, 0, 0, 0, 0, //
        14, 17, 17, 31, 17, 17, 17, // A
        30, 17, 17, 30, 17, 17, 30, // B
        15, 16, 16, 16, 16, 16, 15, // C
        30, 17, 17, 17, 17, 17, 30, // D
        31, 16, 16, 30, 16, 16, 31, // E
        31, 16, 16, 30, 16, 16, 16, // F
        15, 16, 16, 23, 17, 17, 15, // G
        17, 17, 17, 31, 17, 17, 17, // H
        31, 4, 4, 4, 4, 4, 31, // I
        7, 2, 2, 2, 2, 18, 12, // J
        17, 18, 20, 24, 20, 18, 17, // K
        16, 16, 16, 16, 16, 16, 31, // L
        17, 27, 21, 21, 17, 17, 17, // M
        17, 25, 25, 21, 19, 19, 17, // N
        14, 17, 17, 17, 17, 17, 14, // O
        30, 17, 17, 30, 16, 16, 16, // P
        14, 17, 17, 17, 21, 18, 13, // Q
        30, 17, 17, 30, 20, 18, 17, // R
        15, 16, 16, 14, 1, 1, 30, // S
        31, 4, 4, 4, 4, 4, 4, // T
        17, 17, 17, 17, 17, 17, 14, // U
        17, 17, 17, 17, 17, 10, 4, // V
        17, 17, 17, 21, 21, 27, 17, // W
        17, 17, 10, 4, 10, 17, 17, // X
        17, 17, 10, 4, 4, 4, 4, // Y
        31, 1, 2, 4, 8, 16, 31, // Z
        0, 0, 0, 0, 0, 12, 12, // .
        0, 12, 12, 0, 12, 12, 0, // :
        1, 2, 2, 4, 8, 8, 16, // /
        0, 4, 4, 31, 4, 4, 0, // +
        0, 0, 0, 31, 0, 0, 0, // -
        4, 4, 4, 4, 4, 0, 4, // !
        1, 2, 4, 8, 4, 2, 1, // <
        16, 8, 4, 2, 4, 8, 16, // >
        10, 10, 31, 10, 31, 10, 10, // #
        0, 17, 10, 31, 10, 17, 0, // *
        14, 8, 8, 8, 8, 8, 14, // [
        14, 2, 2, 2, 2, 2, 14, // ]
        25, 25, 2, 4, 8, 19, 19, // %
        14, 17, 2, 4, 4, 0, 4, // ?
        4, 4, 4, 4, 4, 4, 4, // |
        0, 0, 31, 0, 31, 0, 0, // =
        4, 4, 8, 0, 0, 0, 0, // '
        0, 0, 0, 0, 0, 0, 31, // _
    };
}
