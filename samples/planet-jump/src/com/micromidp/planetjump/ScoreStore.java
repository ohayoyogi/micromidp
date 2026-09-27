/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 ohayoyogi */

package com.micromidp.planetjump;

import javax.microedition.rms.RecordStore;

final class ScoreStore {
    private static final String NAME = "planetjump";

    int load() {
        RecordStore rs = null;
        try {
            rs = RecordStore.openRecordStore(NAME, true);
            if (rs.getNumRecords() == 0) return 0;
            byte[] b = rs.getRecord(1);
            return b.length == 4 ? ((b[0] & 255) << 24) | ((b[1] & 255) << 16)
                    | ((b[2] & 255) << 8) | (b[3] & 255) : 0;
        } catch (Exception ignored) { return 0; }
        finally { try { if (rs != null) rs.closeRecordStore(); } catch (Exception ignored) {} }
    }

    void save(int score) {
        RecordStore rs = null;
        try {
            byte[] b = {(byte)(score >> 24), (byte)(score >> 16),
                        (byte)(score >> 8), (byte)score};
            rs = RecordStore.openRecordStore(NAME, true);
            if (rs.getNumRecords() == 0) rs.addRecord(b, 0, 4);
            else rs.setRecord(1, b, 0, 4);
        } catch (Exception ignored) {}
        finally { try { if (rs != null) rs.closeRecordStore(); } catch (Exception ignored) {} }
    }
}
