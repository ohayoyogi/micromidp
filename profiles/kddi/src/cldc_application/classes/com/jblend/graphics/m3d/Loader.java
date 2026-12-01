/*
 * KDDI profile (KDDIP) com.jblend.graphics.m3d, written from the published KDDI Profile
 * Javadoc (Rev 3.00.00); public signatures and constant values match the Phase 3 class
 * library. Part of micromidp, GPL-2.0-only.
 */
package com.jblend.graphics.m3d;

/** Reads a resource of the application's JAR into a byte array. Not part of the API. */
final class Loader {
    private Loader() {
    }

    static byte[] read(String resource) throws java.io.IOException {
        if (resource == null) {
            throw new NullPointerException();
        }
        String name = resource.startsWith("/") ? resource : "/" + resource;
        java.io.InputStream in = Loader.class.getResourceAsStream(name);
        if (in == null) {
            throw new java.io.IOException(resource);
        }
        try {
            java.io.ByteArrayOutputStream out = new java.io.ByteArrayOutputStream();
            byte[] buf = new byte[1024];
            int n;
            while ((n = in.read(buf)) > 0) {
                out.write(buf, 0, n);
            }
            return out.toByteArray();
        } finally {
            in.close();
        }
    }

    static int u16(byte[] d, int at) {
        return (d[at] & 255) | (d[at + 1] & 255) << 8;
    }
}
