/*
 * A small music player: a list of songs, one press to play, Stop, Exit.
 *
 * The songs are Standard MIDI Files of General MIDI programs, played through MMAPI as audio/midi,
 * which every MIDP 2.0 phone has to do; this is the portable part. The last entry is a SMAF file
 * (.mmf, audio/mmf): SMAF is not part of MIDP 2.0, microMIDP plays it as an extension, and a device
 * that does not know the type refuses it with a MediaException, which this MIDlet reports instead of
 * failing. A song whose file is not in the jar does not appear (make-songs.py writes them at build time).
 *
 * It shows what the synthesiser does with real arrangements: drums on channel 10, a dozen programs,
 * expression and pitch bend, up to sixteen voices at once. What it plays is judged by ear; the
 * Player state shown here only says that MMAPI accepted the clip.
 */

import java.io.InputStream;
import java.util.Vector;

import javax.microedition.lcdui.Alert;
import javax.microedition.lcdui.AlertType;
import javax.microedition.lcdui.Command;
import javax.microedition.lcdui.CommandListener;
import javax.microedition.lcdui.Display;
import javax.microedition.lcdui.Displayable;
import javax.microedition.lcdui.List;
import javax.microedition.media.Manager;
import javax.microedition.media.Player;
import javax.microedition.media.PlayerListener;
import javax.microedition.midlet.MIDlet;

public class CanonPlayer extends MIDlet implements CommandListener, PlayerListener {

    /* title, resource, MIME type. The titles are short: "Finished: " + title has to fit the
     * title bar of a 240-pixel-wide screen, which cuts what does not. */
    private static final String[][] SONGS = {
        {"Ringtone",     "/canon-ringtone.mid",  "audio/midi"},
        {"Synth pop",    "/canon-synthpop.mid",  "audio/midi"},
        {"Lo-fi",        "/canon-lofi.mid",      "audio/midi"},
        {"Rock",         "/canon-rock.mid",      "audio/midi"},
        {"Game (SMAF)",  "/canon-game.mmf",      "audio/mmf"},
    };

    private final Command stop = new Command("Stop", Command.SCREEN, 1);
    private final Command exit = new Command("Exit", Command.EXIT, 2);

    private List list;
    private final Vector shown = new Vector();   /* indexes into SONGS of the entries on the list */
    private Player player;
    private int playing = -1;

    protected void startApp() {
        if (list != null) {
            return;
        }
        list = new List("Canon", List.IMPLICIT);
        for (int i = 0; i < SONGS.length; i++) {
            if (exists(SONGS[i][1])) {
                list.append(SONGS[i][0], null);
                shown.addElement(new Integer(i));
            }
        }
        if (shown.size() == 0) {
            list.setTitle("No songs in this build");
        }
        list.addCommand(stop);
        list.addCommand(exit);
        list.setCommandListener(this);
        Display.getDisplay(this).setCurrent(list);
    }

    protected void pauseApp() {
    }

    protected void destroyApp(boolean unconditional) {
        close();
    }

    private boolean exists(String resource) {
        InputStream in = getClass().getResourceAsStream(resource);
        if (in == null) {
            return false;
        }
        try {
            in.close();
        } catch (Exception e) {
            /* the stream was only a probe */
        }
        return true;
    }

    public void commandAction(Command c, Displayable d) {
        if (c == exit) {
            close();
            destroyApp(true);
            notifyDestroyed();
        } else if (c == stop) {
            close();
            list.setTitle("Canon");
        } else if (c == List.SELECT_COMMAND) {
            int at = list.getSelectedIndex();
            if (at >= 0) {
                play(((Integer) shown.elementAt(at)).intValue());
            }
        }
    }

    private void play(int song) {
        InputStream in;

        close();
        in = getClass().getResourceAsStream(SONGS[song][1]);
        try {
            player = Manager.createPlayer(in, SONGS[song][2]);
            player.addPlayerListener(this);
            player.realize();
            player.prefetch();
            player.start();
            playing = song;
            list.setTitle("Playing: " + SONGS[song][0]);
        } catch (Exception e) {
            close();
            Alert a = new Alert("Cannot play", SONGS[song][0] + "\n" + e.toString(), null, AlertType.ERROR);
            a.setTimeout(Alert.FOREVER);
            Display.getDisplay(this).setCurrent(a, list);
        } finally {
            try {
                if (in != null) {
                    in.close();
                }
            } catch (Exception e) {
                /* nothing to do */
            }
        }
    }

    private void close() {
        if (player != null) {
            player.removePlayerListener(this);
            try {
                player.stop();
            } catch (Exception e) {
                /* already stopped */
            }
            player.close();
            player = null;
        }
        playing = -1;
    }

    public void playerUpdate(Player p, String event, Object data) {
        if (p == player && PlayerListener.END_OF_MEDIA.equals(event) && playing >= 0) {
            list.setTitle("Finished: " + SONGS[playing][0]);
            close();
        }
    }
}
