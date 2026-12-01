/*
 * KDDI profile (KDDIP) com.jblend.graphics.m3d, written from the published KDDI Profile
 * Javadoc (Rev 3.00.00); public signatures and constant values match the Phase 3 class
 * library. Part of micromidp, GPL-2.0-only.
 */
package com.jblend.graphics.m3d;

/** Fixed-point helpers shared by the classes of this package. Not part of the API. */
final class Fixed {
    private Fixed() {
    }

    /** Integer square root of a non-negative long. */
    static int isqrt(long v) {
        long r, bit;
        if (v <= 0) {
            return 0;
        }
        r = 0;
        bit = 1L << 62;
        while (bit > v) {
            bit >>= 2;
        }
        while (bit != 0) {
            if (v >= r + bit) {
                v -= r + bit;
                r = (r >> 1) + bit;
            } else {
                r >>= 1;
            }
            bit >>= 2;
        }
        return (int) r;
    }

    /*
     * sin and cos in fixed point for angles of 4096 to a turn, from a quarter-wave table of
     * 1025 entries computed at class initialisation (CLDC 1.1 has Math.sin).
     */
    private static final int[] SIN = new int[1025];

    static {
        for (int i = 0; i <= 1024; i++) {
            SIN[i] = (int) Math.floor(Math.sin(i * Math.PI / 2048.0) * 4096.0 + 0.5);
        }
    }

    static int sin(int a) {
        a &= 4095;
        if (a < 1024) return SIN[a];
        if (a < 2048) return SIN[2048 - a];
        if (a < 3072) return -SIN[a - 2048];
        return -SIN[4096 - a];
    }

    static int cos(int a) {
        return sin(a + 1024);
    }
}
