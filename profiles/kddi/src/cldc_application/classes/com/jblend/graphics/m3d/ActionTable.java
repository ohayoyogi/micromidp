/*
 * KDDI profile (KDDIP) com.jblend.graphics.m3d, written from the published KDDI Profile
 * Javadoc (Rev 3.00.00); public signatures and constant values match the Phase 3 class
 * library. Part of micromidp, GPL-2.0-only.
 */
package com.jblend.graphics.m3d;

/**
 * Animation data (MTRA). The bytes are kept as given; the native renderer reads them at
 * draw time. Only the counts are read here, to validate the data and answer queries.
 */
public class ActionTable {
    final byte[] data;
    private final int[] frames;

    public ActionTable(byte[] data) {
        if (data == null) {
            throw new NullPointerException();
        }
        this.data = data;
        this.frames = scan(data);
    }

    public ActionTable(String resource) throws java.io.IOException {
        this(Loader.read(resource));
    }

    public int getNumActions() {
        return frames.length;
    }

    public int getNumFrames(int actionIndex) {
        if (actionIndex < 0 || actionIndex >= frames.length) {
            throw new IndexOutOfBoundsException();
        }
        return frames[actionIndex];
    }

    /** Keyframe counts per action, walking the layout the native loader reads. */
    private static int[] scan(byte[] d) {
        try {
            if (d[0] != 'M' || d[1] != 'T' || d[3] != 0 || d[2] < 2 || d[2] > 5) {
                throw new IllegalArgumentException();
            }
            int version = d[2];
            int actions = Loader.u16(d, 4), bones = Loader.u16(d, 6);
            int at = 8 + 16 + 4;
            int[] frames = new int[actions];
            for (int a = 0; a < actions; a++) {
                frames[a] = Loader.u16(d, at);
                at += 2;
                for (int b = 0; b < bones; b++) {
                    int type = d[at++] & 255;
                    switch (type) {
                    case 0: at += 24; break;
                    case 1: break;
                    case 2: at = track(d, track(d, track(d, at, 8), 8), 8); at = track(d, at, 4); break;
                    case 3: at += 6; at = track(d, at, 8); at += 2; break;
                    case 4: at = track(d, at, 8); at = track(d, at, 4); break;
                    case 5: at = track(d, at, 8); break;
                    case 6: at = track(d, track(d, at, 8), 8); at = track(d, at, 4); break;
                    default: throw new IllegalArgumentException();
                    }
                }
                if (version >= 5) {
                    at += 2 + Loader.u16(d, at) * 6;
                }
            }
            if (at > d.length) {
                throw new IllegalArgumentException();
            }
            return frames;
        } catch (ArrayIndexOutOfBoundsException e) {
            throw new IllegalArgumentException();
        }
    }

    private static int track(byte[] d, int at, int entry) {
        return at + 2 + Loader.u16(d, at) * entry;
    }
}
