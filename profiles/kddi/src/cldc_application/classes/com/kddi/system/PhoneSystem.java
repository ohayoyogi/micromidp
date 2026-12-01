/*
 * KDDI profile (KDDIP) com.kddi.system, written from the published KDDI Profile
 * Javadoc (Rev 3.00.00). Part of micromidp, GPL-2.0-only.
 */
package com.kddi.system;

/**
 * This target has no LED, vibrator, backlight control, battery gauge or radio, so the
 * control methods are ignored and the status methods return NO_SUPPORT, as the
 * specification defines for a terminal without the function.
 */
public class PhoneSystem {
    public static final int NO_SUPPORT = -1;

    public static final int ATTR_ONOFF = 0;
    public static final int ATTR_PATTERN = 1;
    public static final int ATTR_COLOR = 2;

    public static final int DEVICE_OFF = 0;
    public static final int DEVICE_ON = 1;

    public static final int PATTERN1 = 256;
    public static final int PATTERN2 = 512;
    public static final int PATTERN3 = 1024;
    public static final int PATTERN4 = 2048;
    public static final int PATTERN5 = 4096;
    public static final int PATTERN6 = 8192;
    public static final int PATTERN7 = 16384;
    public static final int PATTERN8 = 32768;

    public static final int COLOR_DEFAULT = 16777216;
    public static final int COLOR_GREEN = 33554432;
    public static final int COLOR_RED = 67108864;
    public static final int COLOR_BLUE = 134217728;

    public static final int MAX_TIMEOUT = 60000;

    public static final int NONE = 0;
    public static final int LOW = 1;
    public static final int MIDDLE = 2;
    public static final int HIGH = 3;
    public static final int MAX = 4;
    public static final int CHARGING = 4;

    /** Manufacturer code and model code, four alphanumeric characters. */
    private static final String ID = "0000";

    public PhoneSystem() {
    }

    public static String getID() {
        return ID;
    }

    public static int getIntensity() {
        return NO_SUPPORT;
    }

    public static int getPowerSupply() {
        return NO_SUPPORT;
    }

    public static void onIncallLed(int color, int timeout) {
    }

    public static void onIncallLed(int color, int pattern, int timeout) {
    }

    public static void offIncallLed() {
    }

    public static int getIncallLedStatus(int attr) {
        return NO_SUPPORT;
    }

    public static void onVibration(int timeout) {
    }

    public static void onVibration(int pattern, int timeout) {
    }

    public static void offVibration() {
    }

    public static int getVibrationStatus(int attr) {
        return NO_SUPPORT;
    }

    public static void onDisplayBacklight() {
    }

    public static void offDisplayBacklight() {
    }

    public static int getDisplayBacklightStatus() {
        return NO_SUPPORT;
    }

    public static boolean isSecretMode() {
        return false;
    }

    public static boolean setSecretMode(boolean secret) {
        return false;
    }

    public static boolean isSupportedEightDirections() {
        return false;
    }

    /**
     * The keys held now, from the target's input (javacall's vkvm_key_bits()).
     * isSupportedEightDirections() is false, so the diagonal bits (20-23) stay 0 for
     * either argument.
     */
    public static int getKeyState(boolean eightDirections) {
        return keyBits() & ~0x00F00000;
    }

    private static native int keyBits();

    /** The MIDP frame buffer of this port is RGB565. */
    public static int getColorDepth(int color) {
        if (color == COLOR_RED || color == COLOR_BLUE) {
            return 5;
        }
        if (color == COLOR_GREEN) {
            return 6;
        }
        return 0;
    }
}
