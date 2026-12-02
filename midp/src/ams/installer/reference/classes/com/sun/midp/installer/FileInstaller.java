/*
 *
 *
 * Copyright  1990-2007 Sun Microsystems, Inc. All Rights Reserved.
 * DO NOT ALTER OR REMOVE COPYRIGHT NOTICES OR THIS FILE HEADER
 * 
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License version
 * 2 only, as published by the Free Software Foundation.
 * 
 * This program is distributed in the hope that it will be useful, but
 * WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
 * General Public License version 2 for more details (a copy is
 * included at /legal/license.txt).
 * 
 * You should have received a copy of the GNU General Public License
 * version 2 along with this work; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA
 * 02110-1301 USA
 * 
 * Please contact Sun Microsystems, Inc., 4150 Network Circle, Santa
 * Clara, CA 95054 or visit www.sun.com if you need additional
 * information or have any questions.
 */

package com.sun.midp.installer;

import java.io.ByteArrayInputStream;
import java.io.ByteArrayOutputStream;
import java.io.IOException;
import javax.microedition.io.ConnectionNotFoundException;
import javax.microedition.io.Connector;
import javax.microedition.io.InputConnection;
import com.sun.midp.io.j2me.storage.RandomAccessStream;
import com.sun.midp.io.FileUrl;
import com.sun.midp.jarutil.JarReader;
import com.sun.midp.midlet.MIDletSuite;
import com.sun.midp.midletsuite.MIDletSuiteCorruptedException;
import com.sun.midp.midletsuite.MIDletSuiteImpl;
import com.sun.midp.midletsuite.MIDletSuiteStorage;
import com.sun.midp.midletsuite.MIDletSuiteLockedException;

/**
 * An Installer allowing to install a midlet suite from a file.
 * If the midlet suite is given by a descriptor file, the jar
 * URL specified in the descriptor must have a "file" scheme.
 */
public class FileInstaller extends Installer {
    /** Number of bytes to read at one time when copying a file. */
    private static final int CHUNK_SIZE = 10 * 1024;
    
    /**
     * Constructor of the FileInstaller.
     */
    public FileInstaller() {
        super();                
    }

    /** Finds a standalone local JAR that is already installed with the same contents. */
    public static int findInstalledJar(String url) throws IOException,
            MIDletSuiteCorruptedException, MIDletSuiteLockedException {
        String path = FileUrl.decodeFilePath(getUrlPath(FileUrl.encodeFilePath(url)));
        byte[] manifest = JarReader.readJarEntry(path, MIDletSuite.JAR_MANIFEST);
        if (manifest == null) {
            return MIDletSuite.UNUSED_SUITE_ID;
        }

        ManifestProperties properties = new ManifestProperties();
        properties.load(new ByteArrayInputStream(manifest));
        String name = properties.getProperty(MIDletSuite.SUITE_NAME_PROP);
        String vendor = properties.getProperty(MIDletSuite.VENDOR_PROP);
        String version = properties.getProperty(MIDletSuite.VERSION_PROP);
        if (name == null || vendor == null || version == null) {
            return MIDletSuite.UNUSED_SUITE_ID;
        }

        MIDletSuiteStorage storage = MIDletSuiteStorage.getMIDletSuiteStorage();
        int id = storage.getSuiteID(vendor, name);
        if (id == MIDletSuite.UNUSED_SUITE_ID) {
            return id;
        }
        MIDletSuiteImpl suite = storage.getMIDletSuite(id, false);
        if (suite == null) {
            return MIDletSuite.UNUSED_SUITE_ID;
        }
        try {
            String installedPath = storage.getMidletSuiteJarPath(id);
            String jadUrl = suite.getInstallInfo().getJadUrl();
            // microMIDP: a descriptor-installed suite may supply extra properties.
            if (installedPath != null && (jadUrl == null || jadUrl.length() == 0) &&
                    version.equals(suite.getProperty(MIDletSuite.VERSION_PROP)) &&
                    sameArchive(path, installedPath)) {
                return id;
            }
            return MIDletSuite.UNUSED_SUITE_ID;
        } finally {
            suite.close();
        }
    }

    private static boolean sameArchive(String first, String second) throws IOException {
        RandomAccessStream left = new RandomAccessStream();
        RandomAccessStream right = new RandomAccessStream();
        left.connect(first, Connector.READ);
        try {
            right.connect(second, Connector.READ);
            try {
                if (left.getSizeOf() != right.getSizeOf()) {
                    return false;
                }
                byte[] leftBytes = new byte[4096];
                byte[] rightBytes = new byte[leftBytes.length];
                for (;;) {
                    int length = left.readBytes(leftBytes, 0, leftBytes.length);
                    if (length != right.readBytes(rightBytes, 0, rightBytes.length)) {
                        return false;
                    }
                    if (length <= 0) {
                        return length == -1;
                    }
                    for (int i = 0; i < length; i++) {
                        if (leftBytes[i] != rightBytes[i]) {
                            return false;
                        }
                    }
                }
            } finally {
                right.disconnect();
            }
        } finally {
            left.disconnect();
        }
    }

    /**
     * Downloads an application descriptor file from the given URL.
     *
     * @return a byte array representation of the file or null if not found
     *
     * @exception IOException is thrown if any error prevents the download
     *            of the JAD
     */
    protected byte[] downloadJAD() throws IOException {
        if (info.jadUrl.endsWith(".jar")) {
            throw new InvalidJadException (
                    InvalidJadException.INVALID_JAD_TYPE,
                    Installer.JAR_MT_2);
        } else {
            InputConnection conn;
            ByteArrayOutputStream bos = new ByteArrayOutputStream(CHUNK_SIZE);

            state.beginTransferDataStatus = DOWNLOADING_JAD;
            state.transferStatus = DOWNLOADED_1K_OF_JAD;

            // Encode jad file path in order to keep of 
            // IllegalArgumentException
            String jadUrl = FileUrl.encodeFilePath(info.jadUrl);
            String jadFilename = getUrlPath(jadUrl);

            conn = new RandomAccessStream();

            jadFilename=FileUrl.decodeFilePath(jadFilename);

            try {
                ((RandomAccessStream)conn).connect(jadFilename, Connector.READ);
                info.jadUrl = jadUrl;
            } catch (IOException ioe) {
                // To support installation using "file:" scheme for CHAPI,
                // try to open the URL through GCF
                conn = (InputConnection)Connector.open(
                        info.jadUrl, Connector.READ);
            }

            try {
                transferData(conn.openInputStream(), bos, CHUNK_SIZE);
            } finally {
                conn.close();
            }
            return bos.toByteArray();
        }
    }

    /**
     * Downloads an application archive file from the given URL into the
     * given file. Automatically handle re-tries.
     *
     * @param filename name of the file to write. This file resides
     *          in the storage area of the given application
     *
     * @return size of the JAR
     *
     * @exception IOException is thrown if any error prevents the download
     *   of the JAR
     */
    protected int downloadJAR(String filename) throws IOException {
        int jarSize;
        InputConnection conn;
        RandomAccessStream jarOutputStream;

        // If jad attribute 'Midlet-Jar-Url' begins with schema 'file:///',
        // than get jar path from this jad attribute,
        // else searching jar file in same directory as a jad file.
        if (!info.jarUrl.startsWith("file:///")) {
            info.jarUrl = info.jadUrl.substring(0,
                    info.jadUrl.lastIndexOf('/') + 1) + info.jarUrl;
        }

        // get the path from URI, but first encode it
        String jarFilename = getUrlPath(FileUrl.encodeFilePath(info.jarUrl));
               
        // Open source (jar) file
        try {
            conn = new RandomAccessStream();
            ((RandomAccessStream)conn).connect(
                    FileUrl.decodeFilePath(jarFilename), Connector.READ);
            info.jarUrl = jarFilename;
        } catch (IOException ioe) {
            // To support installation using "file:" scheme for CHAPI,
            // try to open the URL through GCF
            conn = (InputConnection)Connector.open(info.jarUrl, Connector.READ);
        }

        // Open destination (temporary) file
        jarOutputStream = new RandomAccessStream();
        jarOutputStream.connect(filename,
                                RandomAccessStream.READ_WRITE_TRUNCATE);

        // transfer data
        state.beginTransferDataStatus = DOWNLOADING_JAR;
        state.transferStatus = DOWNLOADED_1K_OF_JAR;

        try {
            jarSize = transferData(conn.openInputStream(),
                    jarOutputStream.openOutputStream(), CHUNK_SIZE);
        } finally {
            conn.close();
            jarOutputStream.disconnect();
        }
        return jarSize;
    }

    /**
     * Compares two URLs for equality in sense that they have the same
     * scheme, host and path.
     *
     * @param url1 the first URL for comparision
     * @param url2 the second URL for comparision
     *
     * @return true if the scheme, host and path of the first given url
     *              is identical to the scheme, host and path of the second
     *              given url; false otherwise
     */
    protected boolean isSameUrl(String url1, String url2) {
        try {
            String defaultScheme = "file";
            String scheme1 = getUrlScheme(url1, defaultScheme);
            String scheme2 = getUrlScheme(url2, defaultScheme);

            if (url1.equals(url2)) {
                return true;
            }
        } catch (NullPointerException npe) {
            // no match, fall through
        }

        return true;
    }

    /**
     * Stops the installation. If installer is not installing then this
     * method has no effect. This will cause the install method to
     * throw an IOException if the install is not writing the suite
     * to storage which is the point of no return.
     *
     * @return true if the install will stop, false if it is too late
     */
    public boolean stopInstalling() {

        boolean res = super.stopInstalling();
        if (!res) {
            return res;
        }

        /* some additional actions can be added here */

        return true;
    }    
}
