/*
 * Case folding.
 *
 * Two functions, used from one place: javautil_wcsnicmp, which is how MIDP compares
 * things that are defined to be case-insensitive -- URL schemes, jar manifest attribute
 * names, MIME types. They fold in place, over a caller-supplied buffer, with a count
 * rather than a terminator.
 *
 * The fold is ASCII only, and that is a decision rather than a shortcut.
 *
 * Correct Unicode case folding is not a per-character function: it is locale-sensitive
 * (the Turkish dotless i maps 'I' to 'ı', not 'i') and not length-preserving (German ß
 * uppercases to two characters). This interface is per-character and in-place, so it
 * cannot express either. Every caller is comparing a protocol token that is defined by
 * its specification to be ASCII, so ASCII folding gives the right answer for all of them,
 * and leaving everything else untouched means a non-ASCII string compares equal to
 * itself -- which is the property the callers actually rely on.
 *
 * Folding non-ASCII with a table would be worse: it would produce a fold that is wrong
 * for some locale, in a comparison whose correct answer never depended on it.
 */

#include <javacall_string.h>

javacall_result javacall_towupper(javacall_utf16 *chars, unsigned int count) {
    unsigned int i;

    if (chars == NULL) {
        return JAVACALL_FAIL;
    }
    for (i = 0; i < count; i++) {
        if (chars[i] >= 'a' && chars[i] <= 'z') {
            chars[i] = (javacall_utf16) (chars[i] - 'a' + 'A');
        }
    }
    return JAVACALL_OK;
}

javacall_result javacall_towlower(javacall_utf16 *chars, unsigned int count) {
    unsigned int i;

    if (chars == NULL) {
        return JAVACALL_FAIL;
    }
    for (i = 0; i < count; i++) {
        if (chars[i] >= 'A' && chars[i] <= 'Z') {
            chars[i] = (javacall_utf16) (chars[i] - 'A' + 'a');
        }
    }
    return JAVACALL_OK;
}
