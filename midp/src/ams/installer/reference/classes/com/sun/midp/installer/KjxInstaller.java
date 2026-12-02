/* SPDX-License-Identifier: GPL-2.0-only */

package com.sun.midp.installer;

import java.io.IOException;
import java.io.InputStream;
import javax.microedition.io.Connector;

import com.sun.midp.io.FileUrl;
import com.sun.midp.io.j2me.storage.RandomAccessStream;
import com.sun.midp.midlet.MIDletSuite;
import com.sun.midp.midletsuite.MIDletSuiteLockedException;

/** Installs the descriptor and archive of a local KDDI KJX as one suite. */
public class KjxInstaller extends FileInstaller {
    private static final int MAX_JAR_SIZE = 64 * 1024 * 1024;
    private static final int ZIP_END_SIZE = 22;
    private static final int ZIP_END_WINDOW = ZIP_END_SIZE + 0xffff;
    private static final int ZIP_SCAN_BUFFER_SIZE = 1024;
    private static final int COPY_BUFFER_SIZE = 10 * 1024;

    private RandomAccessStream container;
    private int jarOffset;
    private int jarLength;

    public int installJad(String location, int storageId, boolean force,
            boolean removeRMS, InstallListener listener)
            throws IOException, MIDletSuiteLockedException {
        String url = FileUrl.encodeFilePath(location);
        container = new RandomAccessStream();
        try {
            String path = location.startsWith("file:///") ? location.substring(8)
                    : FileUrl.decodeFilePath(getUrlPath(url));
            container.connect(path, Connector.READ);
            return super.installJad(url, storageId, force, removeRMS, listener);
        } finally {
            try {
                container.disconnect();
            } catch (IOException ignored) {
                // Closing the input cannot undo an installation already committed.
            }
            container = null;
        }
    }

    protected byte[] downloadJAD() throws IOException {
        // The same layout as tools/kjx.py. Embedded file names have no role in opening files.
        byte[] header = new byte[5];
        readFully(header);
        int containerNameLength = header[4] & 0xff;
        if (header[0] != 'K' || header[1] != 'J' || header[2] != 'X' ||
                containerNameLength == 0) {
            throw new IOException("Invalid KJX header");
        }

        int descriptorHeader = header.length + containerNameLength;
        container.setPosition(descriptorHeader);
        byte[] sizes = new byte[3];
        readFully(sizes);
        int jadLength = ((sizes[0] & 0xff) << 8) | (sizes[1] & 0xff);
        int descriptorNameLength = sizes[2] & 0xff;
        int jadOffset = descriptorHeader + sizes.length + descriptorNameLength;
        jarOffset = jadOffset + jadLength;
        int available = container.getSizeOf() - jarOffset;
        if (descriptorNameLength == 0 || jadLength == 0 || available < ZIP_END_SIZE + 4 ||
                available > MAX_JAR_SIZE) {
            throw new IOException("Invalid KJX descriptor or archive length");
        }

        container.setPosition(jadOffset);
        byte[] jad = new byte[jadLength];
        readFully(jad);
        byte[] jarMagic = new byte[4];
        readFully(jarMagic);
        if (readIntLE(jarMagic, 0) != 0x04034b50) {
            throw new IOException("KJX archive is not a JAR");
        }
        jarLength = findJarLength(available);
        state.jadEncoding = "Shift_JIS";
        return jad;
    }

    protected void checkJadAttributes() throws InvalidJadException {
        // The embedded archive is the only download source, even if the JAD names another URL.
        state.jadProps.setProperty(MIDletSuite.JAR_URL_PROP, info.jadUrl);
        state.jadProps.setProperty(MIDletSuite.JAR_SIZE_PROP, Integer.toString(jarLength));
        super.checkJadAttributes();
    }

    protected int downloadJAR(String filename) throws IOException {
        container.setPosition(jarOffset);
        RandomAccessStream out = new RandomAccessStream();
        out.connect(filename, RandomAccessStream.READ_WRITE_TRUNCATE);
        state.beginTransferDataStatus = DOWNLOADING_JAR;
        state.transferStatus = DOWNLOADED_1K_OF_JAR;
        try {
            return transferData(new InputStream() {
                private int remaining = jarLength;

                public int read(byte[] buffer, int offset, int length) throws IOException {
                    if (length == 0) {
                        return 0;
                    }
                    if (remaining == 0) {
                        return -1;
                    }
                    int count = container.readBytes(buffer, offset, Math.min(length, remaining));
                    if (count <= 0) {
                        throw new IOException("Truncated KJX archive");
                    }
                    remaining -= count;
                    return count;
                }

                public int read() throws IOException {
                    byte[] one = new byte[1];
                    return read(one, 0, 1) < 0 ? -1 : (one[0] & 0xff);
                }
            }, out.openOutputStream(), COPY_BUFFER_SIZE);
        } finally {
            out.disconnect();
        }
    }

    private void readFully(byte[] bytes) throws IOException {
        readFully(bytes, bytes.length);
    }

    private void readFully(byte[] bytes, int length) throws IOException {
        for (int offset = 0; offset < length; ) {
            int count = container.readBytes(bytes, offset, length - offset);
            if (count <= 0) {
                throw new IOException("Truncated KJX container");
            }
            offset += count;
        }
    }

    /** Locate the end of the ZIP archive, excluding any KJX trailer. */
    private int findJarLength(int available) throws IOException {
        byte[] block = new byte[Math.min(available, ZIP_SCAN_BUFFER_SIZE)];
        int searchStart = Math.max(0, available - ZIP_END_WINDOW);
        int blockEnd = available;
        while (blockEnd - searchStart >= ZIP_END_SIZE) {
            int blockStart = Math.max(searchStart, blockEnd - block.length);
            int length = blockEnd - blockStart;
            container.setPosition(jarOffset + blockStart);
            readFully(block, length);
            for (int i = length - ZIP_END_SIZE; i >= 0; i--) {
                if (readIntLE(block, i) != 0x06054b50) {
                    continue;
                }
                int recordOffset = blockStart + i;
                int entries = readShortLE(block, i + 10);
                int directorySize = readIntLE(block, i + 12);
                int directoryOffset = readIntLE(block, i + 16);
                int end = recordOffset + ZIP_END_SIZE + readShortLE(block, i + 20);
                if (readIntLE(block, i + 4) == 0 && entries > 0 &&
                        readShortLE(block, i + 8) == entries && directorySize >= 46 &&
                        directoryOffset > 0 && directoryOffset <= recordOffset &&
                        directorySize == recordOffset - directoryOffset && end <= available) {
                    return end;
                }
            }
            // microMIDP: overlap reads so records crossing a block boundary fit in RAM.
            blockEnd = blockStart + ZIP_END_SIZE - 1;
        }
        throw new IOException("KJX archive has no valid ZIP directory");
    }

    private static int readShortLE(byte[] bytes, int offset) {
        return (bytes[offset] & 0xff) | ((bytes[offset + 1] & 0xff) << 8);
    }

    private static int readIntLE(byte[] bytes, int offset) {
        return readShortLE(bytes, offset) | (readShortLE(bytes, offset + 2) << 16);
    }
}
