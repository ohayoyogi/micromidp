package com.kddi.media;

import javax.microedition.lcdui.Canvas;
import javax.microedition.lcdui.Graphics;
import javax.microedition.media.Manager;
import javax.microedition.media.MediaException;
import javax.microedition.media.Player;
import javax.microedition.media.control.VolumeControl;
import java.io.IOException;

/** KDDI Profile's in-memory SMAF player, backed by the platform MMAPI synthesizer. */
public class MediaPlayerBox extends Canvas {
    private static final int BACKGROUND = 1;
    private static final String SMAF_MIME_TYPE = "application/vnd.smaf";

    private MediaResource resource;
    private Player player;
    private int volume = 100;

    public MediaPlayerBox(int mode) {
        if (mode != BACKGROUND) {
            throw new IllegalArgumentException();
        }
    }

    protected void paint(Graphics graphics) {
        // Sound-only playback leaves the current Canvas in charge of drawing.
    }

    public synchronized MediaResource getResource() {
        return resource;
    }

    public synchronized void setResource(MediaResource value) {
        if (value == null) {
            throw new NullPointerException();
        }
        if (resource != null) {
            throw new IllegalStateException();
        }
        value.attach(this);
        resource = value;
    }

    public synchronized void unsetResource(MediaResource value) {
        if (value == null || resource != value || isPlaying()) {
            return;
        }
        closePlayer();
        value.detach(this);
        resource = null;
    }

    public synchronized void setVolume(int value) {
        volume = Math.max(0, Math.min(100, value));
        if (player != null) {
            applyVolume();
        }
    }

    public synchronized int getVolume() {
        return volume;
    }

    private void applyVolume() {
        VolumeControl control = (VolumeControl) player.getControl("VolumeControl");
        if (control != null) {
            control.setLevel(volume);
        }
    }

    public synchronized void play(int repeatCount) {
        if (resource == null) {
            throw new IllegalStateException();
        }
        if (repeatCount <= 0) {
            throw new IllegalArgumentException();
        }
        if (isPlaying()) {
            return;
        }
        closePlayer();
        // microMIDP: allow games to call the audio API on boards without a SMAF backend.
        if (Manager.getSupportedProtocols(SMAF_MIME_TYPE).length == 0) {
            return;
        }
        try {
            player = Manager.createPlayer(resource.open(), SMAF_MIME_TYPE);
            player.setLoopCount(repeatCount);
            player.realize();
            applyVolume();
            player.start();
        } catch (IOException e) {
            closePlayer();
            throw new IllegalStateException(e.toString());
        } catch (MediaException e) {
            closePlayer();
            throw new IllegalStateException(e.toString());
        }
    }

    public synchronized void stop() {
        if (resource == null) {
            throw new IllegalStateException();
        }
        closePlayer();
    }

    synchronized void disposeResource(MediaResource value) {
        if (resource == value) {
            closePlayer();
            resource = null;
        }
    }

    private void closePlayer() {
        if (player != null) {
            player.close();
            player = null;
        }
    }

    private boolean isPlaying() {
        return player != null && player.getState() == Player.STARTED;
    }
}
