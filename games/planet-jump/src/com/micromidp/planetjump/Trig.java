/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 ohayoyogi */

package com.micromidp.planetjump;

/** 8.8 fixed-point trigonometry with a precomputed quarter wave. */
final class Trig {
    private static final int[] Q = {
        0,13,25,38,50,62,74,86,98,109,120,131,142,152,162,171,181,
        189,198,206,213,220,226,232,237,242,246,250,253,255,256,256,256
    };
    private Trig() {}

    static int sin(int angle) {
        int a = angle & 255, quadrant = a >> 6, i = a & 63;
        int index = (i + 1) >> 1;
        if (index > 32) index = 32;
        if (quadrant == 1 || quadrant == 3) index = 32 - index;
        int v = Q[index];
        return quadrant >= 2 ? -v : v;
    }

    static int cos(int angle) { return sin(angle + 64); }

    static int angleFor(int dx, int dy) {
        int best = 0, bestDot = -2147483647;
        for (int a = 0; a < 256; a += 4) {
            int dot = dx * cos(a) + dy * sin(a);
            if (dot > bestDot) { bestDot = dot; best = a; }
        }
        return best;
    }
}
