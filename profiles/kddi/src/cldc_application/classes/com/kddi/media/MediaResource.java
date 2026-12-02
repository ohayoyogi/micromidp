package com.kddi.media;

import java.io.ByteArrayInputStream;

/** In-memory SMAF resource used by the KDDI Profile media player. */
public class MediaResource {
    private byte[] data;
    private final String selector;
    private MediaPlayerBox owner;

    public MediaResource(byte[] data, String selector) {
        if (data == null || selector == null) throw new NullPointerException();
        this.data = data;
        this.selector = selector;
    }

    public void dispose() {
        MediaPlayerBox oldOwner;
        synchronized (this) {
            data = null;
            oldOwner = owner;
            owner = null;
        }
        if (oldOwner != null) {
            oldOwner.disposeResource(this);
        }
    }

    synchronized void attach(MediaPlayerBox box) {
        if (data == null || owner != null) {
            throw new IllegalStateException();
        }
        if (!"devm39z".equals(selector) || data.length < 8 ||
            data[0] != 'M' || data[1] != 'M' || data[2] != 'M' || data[3] != 'D') {
            throw new IllegalArgumentException();
        }
        owner = box;
    }

    synchronized void detach(MediaPlayerBox box) {
        if (owner == box) {
            owner = null;
        }
    }

    synchronized ByteArrayInputStream open() {
        if (data == null) {
            throw new IllegalStateException();
        }
        return new ByteArrayInputStream(data);
    }
}
