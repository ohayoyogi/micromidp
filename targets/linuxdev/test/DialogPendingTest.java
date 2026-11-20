package com.sun.midp.chameleon.input;

import java.lang.reflect.Field;
import javax.microedition.lcdui.Display;
import javax.microedition.lcdui.Displayable;
import sun.misc.Unsafe;

/** Host test of the real session's handoff to an arbitrary input mode. */
public final class DialogPendingTest {
    private static final class Component implements TextInputComponent {
        String value = "old";
        int commits;
        public void dialogResult(String text) { value = text; }
        public String dialogCurrentText() { return value; }
        public String getInitialInputMode() { return null; }
        public int getConstraints() { return 0; }
        public int getAvailableSize() { return 20; }
        public void commit(String text) { value += text; commits++; }
        public void notifyModeChanged() { }
        public void clear(int num) { }
        public Display getDisplay() { return null; }
        public boolean isClearKey(int key) { return false; }
        public boolean isNewlineKey(int key) { return false; }
    }
    private static final class Mode implements InputMode {
        InputModeMediator mediator;
        final boolean commitOnEnd;
        int ends, begins;
        char pending = 'x';
        Mode(boolean commitOnEnd) { this.commitOnEnd = commitOnEnd; }
        public boolean supportsConstraints(int constraints) { return true; }
        public String getName() { return "test"; }
        public String getCommandName() { return "test"; }
        public void beginInput(InputModeMediator m, String subset, int constraints) {
            mediator = m; begins++;
        }
        public int processKey(int key, boolean longPress) { return KEYCODE_NONE; }
        public char getPendingChar() { return pending; }
        public String getNextMatch() { return null; }
        public boolean hasMoreMatches() { return false; }
        public String[] getMatchList() { return new String[0]; }
        public void endInput() {
            ends++;
            if (commitOnEnd) mediator.commit("x");
            pending = 0;
            mediator = null;
        }
        public Displayable getDisplayable() { return null; }
        public boolean hasDisplayable() { return false; }
        public boolean[][] getIsConstraintsMap() { return new boolean[0][0]; }
    }
    public static void main(String[] args) throws Exception {
        Field field = Unsafe.class.getDeclaredField("theUnsafe");
        field.setAccessible(true);
        Unsafe unsafe = (Unsafe)field.get(null);
        for (int i = 0; i < 2; i++) {
            // Avoid InputModeFactory's target-only native initialization on the host.
            BasicTextInputSession session = (BasicTextInputSession)
                unsafe.allocateInstance(BasicTextInputSession.class);
            Component component = new Component();
            Mode mode = new Mode(i == 1);
            session.textComponent = component;
            session.currentMode = mode;
            mode.beginInput(session, null, 0);
            session.finishDialogPending(component, 'x');
            if (!"oldx".equals(component.value) || component.commits != 1 ||
                mode.ends != 1 || mode.begins != 2 || mode.getPendingChar() != 0 ||
                session.currentMode != mode)
                throw new AssertionError("pending character handoff, mode " + i);
        }
        System.out.println("dialog pending mode handoff: passed");
    }
}
