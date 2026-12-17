// SPDX-License-Identifier: GPL-2.0-only
import javax.microedition.media.Manager;
import javax.microedition.media.Player;
import javax.microedition.media.control.ToneControl;
import javax.microedition.media.control.VolumeControl;
import javax.microedition.midlet.MIDlet;

public final class BurstTest extends MIDlet implements Runnable {
    protected void startApp() {
        new Thread(this).start();
    }

    public void run() {
        try {
            Player player = Manager.createPlayer(Manager.TONE_DEVICE_LOCATOR);
            player.realize();
            ToneControl tone = (ToneControl)player.getControl("ToneControl");
            tone.setSequence(new byte[] {
                ToneControl.VERSION, 1, ToneControl.TEMPO, 30,
                ToneControl.RESOLUTION, 64, 69, 16
            });
            player.setLoopCount(-1);
            VolumeControl volume = (VolumeControl)player.getControl("VolumeControl");
            volume.setLevel(100);
            player.start();
            Thread.sleep(1200);
            for (int i = 0; i < 256; i++) {
                volume.setLevel((i & 1) * 100);
            }
            volume.setLevel(0);
            volume.setLevel(30);
            Thread.sleep(1200);
            player.close();
            System.out.println("media-volume passed");
        } catch (Throwable failure) {
            failure.printStackTrace();
        }
        notifyDestroyed();
    }

    protected void pauseApp() {}
    protected void destroyApp(boolean unconditional) {}
}
