/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 ohayoyogi */

package com.micromidp.planetjump;

/** Maintains a bounded, always-forward chain of reachable planets. */
final class StageGenerator {
    private int seed = 0x51a7c3;

    private int random(int n) {
        seed = seed * 1103515245 + 12345;
        return ((seed >>> 16) & 0x7fff) % n;
    }

    void reset(Planet[] p, int width, int height) {
        p[0].set(width / 2, height - 58, 27, Planet.NORMAL, 0);
        for (int i = 1; i < p.length; i++) placeAfter(p[i], p[i - 1], i, width);
    }

    void recycle(Planet[] p, int width, int landed, int progress) {
        // Planets behind the player become the next planets ahead; object count is fixed.
        int farthest = landed;
        for (int i = 0; i < p.length; i++) if (p[i].y < p[farthest].y) farthest = i;
        for (int i = 0; i < p.length; i++) {
            if (p[i].y > p[landed].y + 180) {
                placeAfter(p[i], p[farthest], progress + i, width);
                farthest = i;
            }
        }
    }

    private void placeAfter(Planet out, Planet previous, int progress, int width) {
        int intro = progress < 4 ? 1 : 0;
        int radius = intro != 0 ? 25 : 15 + random(10);
        int distance = intro != 0 ? 82 + random(16) : 92 + random(22 + progress / 3);
        if (distance > 142) distance = 142;
        int dx = random(width / 2 + 1) - width / 4;
        int x = previous.x + dx;
        if (x < radius + 8) x = radius + 8;
        if (x > width - radius - 8) x = width - radius - 8;
        int kind = Planet.NORMAL;
        if (progress > 7 && progress % 6 == 0) kind = Planet.MOVING;
        else if (progress > 12 && progress % 9 == 0) kind = Planet.CRUMBLING;
        else if (progress > 17 && progress % 7 == 0) kind = Planet.SPIKED;
        out.set(x, previous.y - distance, radius, kind, random(256));
    }
}
