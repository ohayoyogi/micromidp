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

package com.sun.midp.scriptutil;

import java.io.IOException;
import javax.microedition.midlet.MIDlet;
import com.sun.midp.installer.*;
import com.sun.midp.io.FileUrl;
import com.sun.midp.configurator.Constants;
import com.sun.midp.main.Configuration;
import com.sun.midp.midlet.MIDletSuite;
import com.sun.midp.midletsuite.MIDletSuiteCorruptedException;

/**
 * A command-line installer. Allows to install midlet either from
 * an http(s):// or from a file:// URL.
 * <p>
 * The MIDlet uses certain application properties as arguments: </p>
 * <ol>
 *   <li>arg-0: currently must be "I" == install
 *   (for consistency with GraphicalInstaller)</li>
 *   <li>arg-1: URL of the midlet suite to install
 *   <li>arg-2: a storage ID, or "reuse" to open an identical installed JAR
 */
public class CommandLineInstaller extends MIDlet implements InstallListener,
        Runnable {
    /**
     * Create and initialize the MIDlet.
     */
    public CommandLineInstaller() {
        new Thread(this).start();
    }

    /**
     * Start.
     */
    public void startApp() {
    }

    /**
     * Pause; there are no resources that need to be released.
     */
    public void pauseApp() {
    }

    /**
     * Destroy cleans up.
     *
     * @param unconditional is ignored; this object always
     * destroys itself when requested.
     */
    public void destroyApp(boolean unconditional) {
    }

    /** Prints a message about the midlet usage. */
    private void showUsage() {
        System.out.println("Usage: ./runMidlet internal " +
                           "CommandLineInstaller I <url> [storageId|reuse]");
    }

    /** Installs a new MIDlet suite. */
    public void run() {
        Installer installer = null;
        String installerClassName = null;
        final String supportedUrlTypes[] = {
            "http",  "HttpInstaller",
            "https", "HttpInstaller",
            "file", "FileInstaller"
        };

        // parse the arguments
        String arg0 = getAppProperty("arg-0");
        if (arg0 == null || !"I".equals(arg0)) {
            showUsage();
            notifyDestroyed();
            return;
        }

        String url = getAppProperty("arg-1");
        if (url == null) {
            showUsage();
            notifyDestroyed();
            return;
        }

        int storageId = Constants.INTERNAL_STORAGE_ID;
        String strStorageId = getAppProperty("arg-2");
        boolean reuse = "reuse".equals(strStorageId);
        if (strStorageId != null && !reuse) {
            try {
                storageId = Integer.parseInt(strStorageId);
            } catch (NumberFormatException nfe) {
                // Intentionally ignored
            }
        }

        // If a scheme is omitted, handle the url
        // as a file on the local file system.
        int len = url.length();
        String extension = len >= 4 ? url.substring(len - 4) : "";
        boolean kjx = ".kjx".equalsIgnoreCase(extension);
        boolean jarOnly = ".jar".equalsIgnoreCase(extension);
        final String scheme = Installer.getUrlScheme(
                kjx || reuse ? FileUrl.encodeFilePath(url) : url, "file");

        if ("file".equals(scheme) && kjx) {
            installer = new KjxInstaller();
        } else {
            for (int i = 0; i < supportedUrlTypes.length; i += 2) {
                if (supportedUrlTypes[i].equals(scheme)) {
                    installerClassName = "com.sun.midp.installer." +
                        supportedUrlTypes[i+1];
                    break;
                }
            }
        }

        if (installerClassName != null) {
            try {
                installer = (Installer)
                    Class.forName(installerClassName).newInstance();
            } catch (Throwable t) {
                // Intentionally ignored: 'installer' is already null
            }
        }

        if (installer == null) {
            final String errMsg = "'" + scheme + "' URL type is not supported.";
            System.out.println("ERROR: " + errMsg);
            notifyDestroyed();
            return;
        }

        /*
         * microMIDP: the security domain to give an unsigned suite.
         *
         * WHY THIS IS HERE. An unsigned suite lands in unidentified_third_party, whose
         * net_access is ONESHOT -- MIDP asks the user to confirm ONCE PER REQUEST. A
         * headless runMidlet has nothing to answer with, so a MIDlet that makes more than
         * a couple of requests cannot be verified at all. Measured: five keypresses let
         * exactly five requests through and the sixth stopped dead. See issue #91.
         *
         * WHY A PROPERTY RATHER THAN AN ARGUMENT. runMidlet passes exactly three
         * (arg-0..arg-2) and midp_run_midlet_with_args_cp takes exactly three; a fourth
         * would change that signature and everything under it. A property costs this one
         * file and reaches every installer path, the libretro core's included.
         *
         * Installer.setUnsignedSecurityDomain() was already here and nothing called it.
         * Signing instead would not help: the verifier in this build is without_crypto,
         * whose getSecurityDomainName() returns unidentified_third_party without looking
         * at its argument.
         *
         * UNSET MEANS UNCHANGED, and it is unset in every shipped jwc_properties.ini.
         * Setting it hands an unsigned suite whatever permissions that domain grants, so
         * it belongs in a test configuration and nowhere else.
         */
        String domain = Configuration.getProperty("vkvm.unsigned.domain");
        if (domain != null && domain.length() > 0) {
            installer.setUnsignedSecurityDomain(domain);
            System.out.println("Unsigned suites go into the '" + domain +
                               "' security domain (vkvm.unsigned.domain).");
        }

        // install the suite
        int lastInstalledMIDletId;
        try {
            if (reuse && jarOnly && "file".equals(scheme) &&
                    (domain == null || domain.length() == 0)) {
                int installedId = MIDletSuite.UNUSED_SUITE_ID;
                try {
                    installedId = FileInstaller.findInstalledJar(url);
                } catch (IOException ignored) {
                    // The installer reports validation failures and can recover the suite.
                } catch (MIDletSuiteCorruptedException ignored) {
                    // A damaged suite has to go through the installer.
                }
                if (installedId != MIDletSuite.UNUSED_SUITE_ID) {
                    System.out.println("The suite is already installed, ID: " + installedId);
                    notifyDestroyed();
                    return;
                }
            }
            if (jarOnly) {
                lastInstalledMIDletId = installer.installJar(url, null,
                    storageId, false, false, this);
            } else {
                lastInstalledMIDletId =
                    installer.installJad(url, storageId, false, false, this);
            }

            System.out.println("The suite was succesfully installed, ID: " +
                               lastInstalledMIDletId);
        } catch (Throwable t) {
            System.err.println("Error installing the suite: " + t.getMessage());
            t.printStackTrace();
        }

        notifyDestroyed();
    }

    // Implementation of the InstallListener interface.
    // This implementation responds "yes" for all questions
    // to proceed with the installation silently.

    /**
     * Called with the current state of the install so the user can be
     * asked to override the warning. To get the warning from the state
     * call {@link InstallState#getLastException()}. If false is returned,
     * the last exception in the state will be thrown and
     * {@link Installer#wasStopped()} will return true if called.
     *
     * @param state current state of the install.
     *
     * @return true if the user wants to continue, false to stop the install
     */
    public boolean warnUser(InstallState state) {
        return true;
    }

    /**
     * Called with the current state of the install so the user can be
     * asked to confirm the jar download.
     * If false is returned, the an I/O exception thrown and
     * {@link Installer#wasStopped()} will return true if called.
     *
     * @param state current state of the install.
     *
     * @return true if the user wants to continue, false to stop the install
     */
    public boolean confirmJarDownload(InstallState state) {
        return true;
    }

    /**
     * Called with the current status of the install. See
     * {@link Installer} for the status codes.
     *
     * @param status current status of the install.
     * @param state current state of the install.
     */
    public void updateStatus(int status, InstallState state) {
    }

    /**
     * Called with the current state of the install so the user can be
     * asked to confirm if the RMS data should be kept for new version of
     * an updated suite.
     * If false is returned, the an I/O exception thrown and
     * {@link Installer#wasStopped()} will return true if called.
     *
     * @param state current state of the install.
     *
     * @return true if the user wants to keep the RMS data for the next suite
     */
    public boolean keepRMS(InstallState state) {
        return true;
    }

    /**
     * Called with the current state of the install so the user can be
     * asked to confirm the authentication path.
     * If false is returned, the an I/O exception thrown and
     * {@link Installer#wasStopped()} will return true if called.
     *
     * @param state current state of the install.
     *
     * @return true if the user wants to continue, false to stop the install
     */
    public boolean confirmAuthPath(InstallState state) {
        return true;
    }

    /**
     * Called with the current state of the install and the URL where the
     * request is attempted to be redirected so the user can be asked
     * to confirm if he really wants to install from the new location.
     * If false is returned, the an I/O exception thrown and
     * {@link com.sun.midp.installer.Installer#wasStopped()}
     * will return true if called.
     *
     * @param state       current state of the install.
     * @param newLocation new url of the resource to install.
     * 
     * @return true if the user wants to continue, false to stop the install
     */
    public boolean confirmRedirect(InstallState state, String newLocation) {
        return true;
    }
}
