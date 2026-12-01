/*
 * KDDI profile (KDDIP) com.kddi.system, written from the published KDDI Profile
 * Javadoc (Rev 3.00.00). Part of micromidp, GPL-2.0-only.
 */
package com.kddi.system;

/** The operation mode is always normal and the terminal is never folded. */
public class PhoneState {
    public static final int NORMAL_MODE = 0;
    public static final int SLEEP_MODE = 1;
    public static final int FLIP_OPEN = 0;
    public static final int FLIP_CLOSE = 1;

    private static final PhoneState instance = new PhoneState();

    private OperationModeListener operationModeListener;
    private FlipStateListener flipStateListener;

    private PhoneState() {
    }

    public static PhoneState getInstance() {
        return instance;
    }

    public int getOperationMode() {
        return NORMAL_MODE;
    }

    public void setOperationMode(int mode) throws IllegalArgumentException {
        if (mode != NORMAL_MODE && mode != SLEEP_MODE) {
            throw new IllegalArgumentException();
        }
    }

    public int getFlipState() {
        return FLIP_OPEN;
    }

    public void setOperationModeListener(OperationModeListener listener) {
        operationModeListener = listener;
    }

    public void setFlipStateListener(FlipStateListener listener) {
        flipStateListener = listener;
    }
}
