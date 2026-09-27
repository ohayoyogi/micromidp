import javax.microedition.lcdui.*;
import javax.microedition.rms.*;
import javax.microedition.midlet.MIDlet;

/** Explicit writes, close/reopen checks, and an independently observed next launch. */
public class RMSMIDlet extends MIDlet implements CommandListener {
    private static final String STORE = "micromidp-rms-diagnostic";
    private final Form screen = new Form("RMS diagnostic");
    private final Command write = new Command("Write", Command.SCREEN, 1);
    private final Command exit = new Command("Exit", Command.EXIT, 1);
    private String token;
    private boolean initialized;
    protected void startApp() {
        if (!initialized) {
            screen.addCommand(write); screen.addCommand(exit); screen.setCommandListener(this);
            inspect(); initialized = true;
        }
        Display.getDisplay(this).setCurrent(screen);
    }
    private void report(String status, String detail) {
        screen.deleteAll(); screen.append(status + "\n" + detail);
        System.out.println("[RMS] " + status + " " + detail);
    }
    private void inspect() {
        RecordStore rs = null;
        try {
            rs = RecordStore.openRecordStore(STORE, false);
            if (rs.getNumRecords() != 1) throw new RecordStoreException("expected one record");
            String previous = new String(rs.getRecord(1));
            rs.closeRecordStore(); rs = null;
            report("PREVIOUS", previous + "\nCompare with the saved token before pressing Write.");
        } catch (RecordStoreNotFoundException e) {
            report("NO PREVIOUS STORE", "Press Write, record the token, exit and run again.");
        } catch (Exception e) { report("ERROR read/close", e.toString()); }
        finally { close(rs); }
    }
    public void commandAction(Command c, Displayable d) {
        if (c == exit) notifyDestroyed();
        else if (c == write) writeAndCompare();
    }
    private void writeAndCompare() {
        RecordStore rs = null;
        try {
            token = "rms-" + System.currentTimeMillis();
            byte[] value = token.getBytes();
            rs = RecordStore.openRecordStore(STORE, true);
            if (rs.getNumRecords() == 0) {
                if (rs.addRecord(value, 0, value.length) != 1) throw new RecordStoreException("unexpected record ID");
            } else rs.setRecord(1, value, 0, value.length);
            rs.closeRecordStore(); rs = null;
            rs = RecordStore.openRecordStore(STORE, false);
            String got = new String(rs.getRecord(1));
            rs.closeRecordStore(); rs = null;
            if (!token.equals(got)) report("ERROR mismatch", "expected " + token + " got " + got);
            else report("MATCH close/reopen", token + "\nRecord this token. Exit and run again without reinstalling.");
        } catch (Exception e) { report("ERROR write/reopen", e.toString()); }
        finally { close(rs); }
    }
    private void close(RecordStore rs) {
        if (rs != null) try { rs.closeRecordStore(); }
        catch (Exception e) { report("ERROR close", e.toString()); }
    }
    protected void pauseApp() { }
    protected void destroyApp(boolean unconditional) { }
}
