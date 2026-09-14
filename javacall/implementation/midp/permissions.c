/*
 * The security policy, as far as the platform supplies one.
 *
 * MIDP asks the platform whether it wants to override the protection-domain policy: the
 * list of domains, the permission groups, the default and maximum setting of each. A
 * phone operator uses this to ship its own policy without rebuilding MIDP.
 *
 * There is nothing to override here, so every entry point declines and MIDP falls back to
 * the policy files it was built with -- _policy.txt and _function_groups.txt, which are
 * the JTWI ones in this build. Declining is a real answer, not a stub: the return
 * convention is "number of strings, or 0 on error", so returning 0 is what "I have no
 * list" is spelled as.
 *
 * WHY THIS FILE EXISTS AT ALL, rather than using upstream's stub:
 *
 *   upstream's stubs/midp/permissions.c also defines javanotify_security_permission_dialog_finish
 *
 * and javanotify_* functions belong to MIDP, not to the platform -- they are what the
 * platform CALLS. MIDP defines it too, in javanotify_midp_jsr.c, so linking the stub
 * gives a multiple definition. It only shows up in slave mode, because that is when MIDP
 * compiles its half in.
 *
 * The permission dialog is the other half of that: it is genuinely the platform's, and it
 * is declined here for the same reason as the rest -- MIDP's chameleon skin draws its own
 * dialog when the platform has none, and that is the one this build has resources for.
 */

#include <javacall_security.h>

/*
 * The return convention for these is "how many strings did you produce", NOT a
 * javacall_result. Returning JAVACALL_NOT_IMPLEMENTED (-2) here -- which upstream's stub
 * does -- means "minus two strings", and MIDP has no reason to expect a negative count.
 * Zero is the correct way to say "no list".
 */

int javacall_permissions_load_domain_list(javacall_utf8_string *array) {
    (void) array;
    return 0;
}

int javacall_permissions_load_group_list(javacall_utf8_string *array) {
    (void) array;
    return 0;
}

int javacall_permissions_load_group_permissions(javacall_utf8_string *list,
                                                javacall_utf8_string group_name) {
    (void) list;
    (void) group_name;
    return 0;
}

int javacall_permissions_load_group_messages(javacall_utf8_string *list,
                                             javacall_utf8_string group_name) {
    (void) list;
    (void) group_name;
    return 0;
}

int javacall_permissions_get_default_value(javacall_utf8_string domain_name,
                                           javacall_utf8_string group_name) {
    (void) domain_name;
    (void) group_name;
    /* -1: no opinion. MIDP keeps the value from its own policy file. */
    return -1;
}

int javacall_permissions_get_max_value(javacall_utf8_string domain_name,
                                       javacall_utf8_string group_name) {
    (void) domain_name;
    (void) group_name;
    return -1;
}

void javacall_permissions_loading_finished() {
    /* Nothing was loaded, so there is nothing to release. */
}

/* ------------------------------------------------------------------- the dialog */

javacall_result javacall_security_permission_dialog_display(javacall_utf16 *message,
                                                            int messageLength,
                                                            int options) {
    (void) message;
    (void) messageLength;
    (void) options;
    /*
     * Declined, so MIDP draws its own. Answering JAVACALL_OK without showing anything
     * would leave MIDP waiting for javanotify_security_permission_dialog_finish, which
     * nothing would ever call -- a hang at the first permission prompt.
     */
    return JAVACALL_NOT_IMPLEMENTED;
}

/* --------------------------------------------------------------- the key store */

javacall_result javacall_security_keystore_start(javacall_handle *handle) {
    (void) handle;
    /*
     * No platform key store, so no trusted third-party certificates. Untrusted suites
     * still install and run; only signed ones are affected, and nothing in this project
     * installs one.
     */
    return JAVACALL_FAIL;
}

javacall_result javacall_security_keystore_has_next(javacall_handle keyStoreHandle) {
    (void) keyStoreHandle;
    return JAVACALL_FAIL;
}

javacall_result javacall_security_keystore_get_next(javacall_handle keyStoreHandle,
                                                    unsigned short **owner, int *ownerSize,
                                                    javacall_int64 *validityStartMillissec,
                                                    javacall_int64 *validityEndMillisec,
                                                    unsigned char **modulus, int *modulusSize,
                                                    unsigned char **exponent, int *exponentSize,
                                                    char **domain, int *domainSize) {
    (void) keyStoreHandle;
    (void) owner; (void) ownerSize;
    (void) validityStartMillissec; (void) validityEndMillisec;
    (void) modulus; (void) modulusSize;
    (void) exponent; (void) exponentSize;
    (void) domain; (void) domainSize;
    return JAVACALL_FAIL;
}

javacall_result javacall_security_keystore_end(javacall_handle keyStoreHandle) {
    (void) keyStoreHandle;
    return JAVACALL_OK;
}
