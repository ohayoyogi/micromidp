/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 ohayoyogi */

package com.micromidp.planetjump;

final class Planet {
    static final int NORMAL = 0, MOVING = 1, CRUMBLING = 2, SPIKED = 3;
    int x, y, baseX, radius, kind, phase, age;

    void set(int px, int py, int r, int type, int p) {
        x = baseX = px; y = py; radius = r; kind = type; phase = p; age = 0;
    }

    void update() {
        age++;
        if (kind == MOVING) x = baseX + (Trig.sin((phase + age) & 255) * 12 >> 8);
        if (kind == CRUMBLING && age > 220 && radius > 9 && (age & 7) == 0) radius--;
    }
}
