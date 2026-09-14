/*
 * Path conversion. See vkvm_path.h for why this is its own file.
 */

#include "vkvm_path.h"

javacall_result vkvm_path_from_utf16(const javacall_utf16 *src, int srcLen,
                                     char *dst, int dstLen) {
    int i;

    if (src == NULL || dst == NULL || dstLen <= 0) {
        return JAVACALL_FAIL;
    }
    if (srcLen < 0 || srcLen >= dstLen) {
        return JAVACALL_FAIL;
    }

    for (i = 0; i < srcLen; i++) {
        javacall_utf16 c = src[i];
        /*
         * Refuse rather than truncate. A path that silently loses a character is a file
         * that can be created and then never found again, and the symptom appears far
         * from here -- in RMS or in suite storage, as data that vanishes between runs.
         */
        if (c == 0 || c > 0x7F) {
            return JAVACALL_FAIL;
        }
        dst[i] = (char) c;
    }
    dst[srcLen] = '\0';
    return JAVACALL_OK;
}

javacall_result vkvm_path_to_utf16(const char *src,
                                   javacall_utf16 *dst, int *dstLen) {
    int i;
    int cap;

    if (src == NULL || dst == NULL || dstLen == NULL) {
        return JAVACALL_FAIL;
    }
    cap = *dstLen;

    for (i = 0; src[i] != '\0'; i++) {
        if (i >= cap) {
            return JAVACALL_FAIL;
        }
        dst[i] = (javacall_utf16) (unsigned char) src[i];
    }
    *dstLen = i;
    return JAVACALL_OK;
}
