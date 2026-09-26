/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 ohayoyogi */

package com.micromidp.planetjump;

/** Pure calculations kept separate so they can be checked without a display or RMS. */
final class Rules {
    private Rules() {}
    static boolean circlesTouch(int dx, int dy, int radius) {
        return dx * dx + dy * dy <= radius * radius;
    }
    static int landingPoints(int combo, boolean precise) {
        return combo + (precise ? combo : 0);
    }
}
