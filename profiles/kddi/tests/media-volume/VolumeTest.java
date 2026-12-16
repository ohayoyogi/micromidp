// SPDX-License-Identifier: GPL-2.0-only
import com.kddi.media.MediaPlayerBox;
import com.kddi.media.MediaResource;
import javax.microedition.midlet.MIDlet;

public final class VolumeTest extends MIDlet implements Runnable {
    protected void startApp() {
        new Thread(this).start();
    }

    public void run() {
        try {
            MediaPlayerBox box = new MediaPlayerBox(1);
            check(box, 100);
            box.setVolume(Integer.MIN_VALUE);
            check(box, 0);
            box.setResource(new MediaResource(Tone.DATA, "devm39z"));
            box.play(60);
            Thread.sleep(1200);
            box.setVolume(Integer.MAX_VALUE);
            check(box, 100);
            Thread.sleep(1200);
            box.setVolume(0);
            Thread.sleep(1200);
            box.setVolume(40);
            check(box, 40);
            Thread.sleep(1200);
            box.stop();
            box.play(12);
            Thread.sleep(1200);
            box.stop();
            System.out.println("media-volume passed");
        } catch (Throwable failure) {
            failure.printStackTrace();
        }
        notifyDestroyed();
    }

    private static void check(MediaPlayerBox box, int expected) {
        if (box.getVolume() != expected) {
            throw new Error("unexpected volume " + box.getVolume());
        }
    }

    protected void pauseApp() {}
    protected void destroyApp(boolean unconditional) {}
}
