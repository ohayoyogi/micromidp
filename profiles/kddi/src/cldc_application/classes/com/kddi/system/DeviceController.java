/*
 * KDDI profile (KDDIP) com.kddi.system, written from the published KDDI Profile
 * Javadoc (Rev 3.00.00). Part of micromidp, GPL-2.0-only.
 */
package com.kddi.system;

/**
 * No controllable device is provided on this target, so getInstance always fails and
 * no instance can exist.
 */
public abstract class DeviceController {
    protected static final int baseID = 100;

    protected DeviceController() {
    }

    public static final DeviceController getInstance(String deviceName)
            throws DeviceNotSupportedException {
        throw new DeviceNotSupportedException();
    }

    public abstract void setAttribute(int attr, int value);

    public abstract int getAttribute(int attr);

    protected final void setAttributeNative(int id, int attr, int value)
            throws IllegalArgumentException, SecurityException {
        checkNative(id);
    }

    protected final int getAttributeNative(int id, int attr)
            throws IllegalArgumentException, SecurityException {
        checkNative(id);
        return 0;
    }

    private static void checkNative(int id) {
        if (id < baseID) {
            throw new IllegalArgumentException();
        }
        throw new SecurityException();
    }
}
