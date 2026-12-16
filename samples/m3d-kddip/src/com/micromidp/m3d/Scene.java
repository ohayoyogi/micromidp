// SPDX-License-Identifier: MIT
package com.micromidp.m3d;

public interface Scene {
    int LEFT = 1, RIGHT = 2, UP = 4, DOWN = 8;
    int FIRE = 16, STAR = 32, HASH = 64, RESET = 128;
    /** Fixed 1/30 second update. pressed carries rising edges only. */
    void step(int held, int pressed);
    void render(Surface g);
}
