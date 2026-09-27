/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 ohayoyogi */

package com.micromidp.planetjump;

public final class LogicTest {
    private static void check(boolean value, String message) {
        if (!value) throw new RuntimeException(message);
    }

    public static void main(String[] args) {
        check(Trig.cos(0) > 250 && Trig.sin(0) == 0, "angle zero");
        check(Trig.sin(64) > 250 && Trig.cos(64) == 0, "quarter turn");
        check(Trig.angleFor(100, 0) <= 4, "angle right");
        int up = Trig.angleFor(0, -100);
        check(up >= 188 && up <= 196, "angle up");
        check(Rules.circlesTouch(3, 4, 5), "circle boundary");
        check(!Rules.circlesTouch(4, 4, 5), "circle outside");
        check(Rules.landingPoints(3, false) == 3, "normal score");
        check(Rules.landingPoints(3, true) == 6, "precision score");

        Planet[] planets = new Planet[8];
        for (int i = 0; i < planets.length; i++) planets[i] = new Planet();
        new StageGenerator().reset(planets, 240, 320);
        for (int i = 1; i < planets.length; i++) {
            int dy = planets[i - 1].y - planets[i].y;
            check(dy >= 82 && dy <= 142, "reachable vertical gap");
            check(planets[i].x >= planets[i].radius + 8, "left bound");
            check(planets[i].x <= 240 - planets[i].radius - 8, "right bound");
        }
        System.out.println("logic OK");
    }
}
