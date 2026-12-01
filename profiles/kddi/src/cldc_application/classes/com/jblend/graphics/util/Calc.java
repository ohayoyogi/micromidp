/*
 * KDDI profile (KDDIP) com.jblend.graphics.util, written from the published KDDI Profile
 * Javadoc (Rev 3.00.00); public signatures match the Phase 3 class library.
 * Part of micromidp, GPL-2.0-only.
 */
package com.jblend.graphics.util;

/**
 * Fixed-point helpers: angles are 4096 to a full turn and sin/cos return 4096 times the
 * value. sqrt alone works on plain integers.
 */
public final class Calc {
    private Calc() {
    }

    /* A quarter wave, 1025 entries, built once (CLDC 1.1 has Math.sin). */
    private static int[] table;

    private static int[] quarter() {
        int[] t = table;
        if (t == null) {
            t = new int[1025];
            for (int i = 0; i <= 1024; i++) {
                t[i] = (int) Math.floor(Math.sin(i * Math.PI / 2048.0) * 4096.0 + 0.5);
            }
            table = t;
        }
        return t;
    }

    /** The integer square root, rounded down. */
    public static final int sqrt(int x) {
        if (x < 0) {
            throw new IllegalArgumentException();
        }
        int r = 0, bit = 1 << 30;
        while (bit > x) {
            bit >>= 2;
        }
        while (bit != 0) {
            if (x >= r + bit) {
                x -= r + bit;
                r = (r >> 1) + bit;
            } else {
                r >>= 1;
            }
            bit >>= 2;
        }
        return r;
    }

    public static final int sin(int a) {
        int[] t = quarter();
        a &= 4095;
        if (a < 1024) return t[a];
        if (a < 2048) return t[2048 - a];
        if (a < 3072) return -t[a - 2048];
        return -t[4096 - a];
    }

    public static final int cos(int a) {
        return sin(a + 1024);
    }
}
