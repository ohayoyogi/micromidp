/*
 * inflate: zlib / DEFLATE decompression into a caller-sized buffer (RFC 1950, RFC 1951).
 *
 * M3G files compress their object sections with zlib, and the section header gives the
 * uncompressed length, so the whole output buffer is known before decompression starts.
 * That allows the simplest form of inflate: no sliding window of its own, back references
 * read straight from the output. No allocation; tables live on the stack (about 2 KB).
 */
#ifndef VKVM_INFLATE_H
#define VKVM_INFLATE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Inflates a zlib stream (2-byte header, DEFLATE data, Adler-32 trailer) into out, which
 * must be exactly out_len bytes. Returns 0 when the stream decodes to exactly out_len
 * bytes and its Adler-32 matches; -1 otherwise (bad data, wrong length, short input).
 */
int vkvm_zlib_inflate(uint8_t *out, size_t out_len, const uint8_t *in, size_t in_len);

/** Raw DEFLATE, no zlib wrapper. *in_used receives the bytes consumed. Returns 0 or -1. */
int vkvm_inflate(uint8_t *out, size_t out_len, const uint8_t *in, size_t in_len,
                 size_t *in_used);

/** Adler-32 of a buffer, continuing from adler (1 to start). */
uint32_t vkvm_adler32(uint32_t adler, const uint8_t *p, size_t n);

#ifdef __cplusplus
}
#endif

#endif /* VKVM_INFLATE_H */
