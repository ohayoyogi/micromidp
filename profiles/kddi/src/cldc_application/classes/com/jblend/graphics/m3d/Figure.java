/*
 * KDDI profile (KDDIP) com.jblend.graphics.m3d, written from the published KDDI Profile
 * Javadoc (Rev 3.00.00); public signatures and constant values match the Phase 3 class
 * library. Part of micromidp, GPL-2.0-only.
 */
package com.jblend.graphics.m3d;

/**
 * A model (MBAC). The bytes are kept as given and read by the native renderer at draw
 * time; the header is read here to validate the data and count the patterns.
 */
public class Figure extends ObjectBase {
    final byte[] data;
    private final int numPattern;
    int pattern;
    ActionTable actions;
    int actionIndex;
    int actionFrame;

    public Figure(byte[] data) {
        if (data == null) {
            throw new NullPointerException();
        }
        this.data = data;
        this.numPattern = scan(data);
    }

    public Figure(String resource) throws java.io.IOException {
        this(Loader.read(resource));
    }

    private Figure(Figure f) {
        data = f.data;
        numPattern = f.numPattern;
        copyFrom(f);
        pattern = f.pattern;
        actions = f.actions;
        actionIndex = f.actionIndex;
        actionFrame = f.actionFrame;
    }

    public ObjectBase duplicate() {
        return new Figure(this);
    }

    public int getNumPattern() {
        return numPattern;
    }

    public void setPattern(int pattern) {
        this.pattern = pattern;
    }

    public void setActionTable(ActionTable table) {
        actions = table;
        actionIndex = 0;
        actionFrame = 0;
    }

    public ActionTable getActionTable() {
        return actions;
    }

    public void setActionIndex(int action) {
        if (actions == null || action < 0 || action >= actions.getNumActions()) {
            throw new IllegalArgumentException();
        }
        actionIndex = action;
    }

    /** The frame in 16.16 fixed point, as the engine's other APIs take it. */
    public void setActionFrame(int frame) {
        actionFrame = frame;
    }

    private static int scan(byte[] d) {
        try {
            if (d[0] != 'M' || d[1] != 'B' || d[3] != 0 || d[2] < 2 || d[2] > 5) {
                throw new IllegalArgumentException();
            }
            int at = d[2] > 3 ? 8 : 4;
            int polygonFormat = d[2] > 3 ? d[6] : 1;
            at += 8;
            if (polygonFormat >= 3) {
                return Loader.u16(d, at + 6);
            }
            return 1;
        } catch (ArrayIndexOutOfBoundsException e) {
            throw new IllegalArgumentException();
        }
    }
}
