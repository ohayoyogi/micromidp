/*
 * Path conversion for the micromidp javacall port.
 *
 * javacall passes every path as (javacall_utf16*, length) and the buffer is NOT
 * nul-terminated. Every file and directory entry point therefore has to convert before it
 * can touch libc, and getting that conversion wrong is the failure mode this project has
 * already paid for three times on the Vita -- see CLAUDE.md on device prefixes.
 *
 * Two rules that this header exists to keep in one place:
 *
 *   the length is authoritative      Never look for a terminating zero in the input.
 *                                    MIDP builds these buffers by concatenation and the
 *                                    bytes past `len` are whatever was there before.
 *
 *   a device prefix is not a drive   On the Vita a path looks like `ux0:/data/x.jar`.
 *                                    The colon is part of the path, not a separator, and
 *                                    such a path is ABSOLUTE even though it does not
 *                                    begin with '/'. Nothing here may rewrite it, prepend
 *                                    a working directory to it, or split on ':'.
 *                                    That is the whole of what broke miniJVM's
 *                                    File.isAbsolute(), URL.getFile() and PATHSEPARATOR.
 *
 * The conversion itself is deliberately narrow: MIDP's own paths are ASCII (storage root
 * plus suite ids and generated names), so anything outside ASCII is refused rather than
 * silently mangled into a filename that cannot be reopened.
 */

#ifndef VKVM_PATH_H
#define VKVM_PATH_H

#include <javacall_defs.h>

/* Long enough for the storage root plus MIDP's generated names; PATH_MAX is not
 * available on every target this has to build for, so the bound is explicit. */
#define VKVM_PATH_MAX 512

/**
 * Convert a javacall path to a nul-terminated byte string.
 *
 * @param src    UTF-16 path, not nul-terminated
 * @param srcLen number of UTF-16 units in src
 * @param dst    output buffer
 * @param dstLen size of dst in bytes, including room for the terminator
 * @return JAVACALL_OK, or JAVACALL_FAIL if the path does not fit or is not ASCII
 */
javacall_result vkvm_path_from_utf16(const javacall_utf16 *src, int srcLen,
                                     char *dst, int dstLen);

/**
 * Convert a byte string back to UTF-16, for the paths javacall hands back
 * (javacall_dir_get_root_path and friends).
 *
 * @param src    nul-terminated byte string
 * @param dst    output buffer
 * @param dstLen in: capacity of dst in UTF-16 units. out: units written.
 * @return JAVACALL_OK, or JAVACALL_FAIL if it does not fit
 */
javacall_result vkvm_path_to_utf16(const char *src,
                                   javacall_utf16 *dst, int *dstLen);

#endif /* VKVM_PATH_H */
