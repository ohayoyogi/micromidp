/*
 * inflate: see vkvm_inflate.h. Written from RFC 1951 (DEFLATE) and RFC 1950 (zlib).
 */
#include "vkvm_inflate.h"

#include <string.h>

typedef struct {
    const uint8_t *in;
    size_t   in_len, pos;
    uint32_t bits;
    int      nbits;
    int      err;
    uint8_t *out;
    size_t   out_len, out_pos;
} state;

/* A canonical Huffman table: counts per length and symbols sorted by code. */
typedef struct {
    uint16_t count[16];
    uint16_t symbol[288];
} huffman;

static int need(state *s, int n) {
    while (s->nbits < n) {
        if (s->pos >= s->in_len) {
            s->err = 1;
            return 0;
        }
        s->bits |= (uint32_t) s->in[s->pos++] << s->nbits;
        s->nbits += 8;
    }
    return 1;
}

static uint32_t getbits(state *s, int n) {
    uint32_t v;
    if (n == 0) return 0;
    if (!need(s, n)) return 0;
    v = s->bits & ((1u << n) - 1u);
    s->bits >>= n;
    s->nbits -= n;
    return v;
}

/* Builds a table from code lengths; returns 0, or -1 if the lengths over-subscribe. */
static int build(huffman *h, const uint8_t *lengths, int n) {
    uint16_t offs[16];
    int i, left = 1;
    memset(h->count, 0, sizeof h->count);
    for (i = 0; i < n; i++) h->count[lengths[i]]++;
    h->count[0] = 0;
    for (i = 1; i < 16; i++) {
        left <<= 1;
        left -= h->count[i];
        if (left < 0) return -1;
    }
    offs[1] = 0;
    for (i = 1; i < 15; i++) offs[i + 1] = (uint16_t) (offs[i] + h->count[i]);
    for (i = 0; i < n; i++) {
        if (lengths[i]) h->symbol[offs[lengths[i]]++] = (uint16_t) i;
    }
    return 0;
}

/* Decodes one symbol, reading the code a bit at a time (codes are stored MSB first). */
static int decode(state *s, const huffman *h) {
    int code = 0, first = 0, index = 0, len;
    for (len = 1; len < 16; len++) {
        int count;
        code |= (int) getbits(s, 1);
        if (s->err) return -1;
        count = h->count[len];
        if (code - count < first) return h->symbol[index + (code - first)];
        index += count;
        first += count;
        first <<= 1;
        code <<= 1;
    }
    s->err = 1;
    return -1;
}

static const uint16_t len_base[29] = {
    3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31,
    35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258
};
static const uint8_t len_extra[29] = {
    0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0
};
static const uint16_t dist_base[30] = {
    1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193,
    257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577
};
static const uint8_t dist_extra[30] = {
    0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13
};

static int codes(state *s, const huffman *lit, const huffman *dist) {
    for (;;) {
        int sym = decode(s, lit);
        if (sym < 0) return -1;
        if (sym < 256) {
            if (s->out_pos >= s->out_len) return -1;
            s->out[s->out_pos++] = (uint8_t) sym;
        } else if (sym == 256) {
            return 0;
        } else {
            size_t len, d;
            sym -= 257;
            if (sym >= 29) return -1;
            len = len_base[sym] + getbits(s, len_extra[sym]);
            sym = decode(s, dist);
            if (sym < 0 || sym >= 30) return -1;
            d = dist_base[sym] + getbits(s, dist_extra[sym]);
            if (s->err || d > s->out_pos || len > s->out_len - s->out_pos) return -1;
            while (len--) {
                s->out[s->out_pos] = s->out[s->out_pos - d];
                s->out_pos++;
            }
        }
    }
}

static int fixed_block(state *s) {
    uint8_t l[288];
    huffman lit, dist;
    int i;
    for (i = 0; i < 144; i++) l[i] = 8;
    for (; i < 256; i++) l[i] = 9;
    for (; i < 280; i++) l[i] = 7;
    for (; i < 288; i++) l[i] = 8;
    build(&lit, l, 288);
    for (i = 0; i < 30; i++) l[i] = 5;
    build(&dist, l, 30);
    return codes(s, &lit, &dist);
}

static int dynamic_block(state *s) {
    static const uint8_t order[19] = {
        16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15
    };
    uint8_t lengths[320];
    huffman lit, dist, lencode;
    int nlen, ndist, ncode, i;
    nlen = (int) getbits(s, 5) + 257;
    ndist = (int) getbits(s, 5) + 1;
    ncode = (int) getbits(s, 4) + 4;
    if (s->err || nlen > 286 || ndist > 30) return -1;
    memset(lengths, 0, sizeof lengths);
    for (i = 0; i < ncode; i++) lengths[order[i]] = (uint8_t) getbits(s, 3);
    if (s->err || build(&lencode, lengths, 19) < 0) return -1;
    i = 0;
    while (i < nlen + ndist) {
        int sym = decode(s, &lencode), rep;
        uint8_t v = 0;
        if (sym < 0) return -1;
        if (sym < 16) {
            lengths[i++] = (uint8_t) sym;
            continue;
        }
        if (sym == 16) {
            if (i == 0) return -1;
            v = lengths[i - 1];
            rep = 3 + (int) getbits(s, 2);
        } else if (sym == 17) {
            rep = 3 + (int) getbits(s, 3);
        } else {
            rep = 11 + (int) getbits(s, 7);
        }
        if (s->err || i + rep > nlen + ndist) return -1;
        while (rep--) lengths[i++] = v;
    }
    if (lengths[256] == 0) return -1;
    if (build(&lit, lengths, nlen) < 0 || build(&dist, lengths + nlen, ndist) < 0) return -1;
    return codes(s, &lit, &dist);
}

static int stored_block(state *s) {
    size_t len;
    s->bits = 0;            /* to a byte boundary */
    s->nbits = 0;
    if (s->in_len - s->pos < 4) return -1;
    len = s->in[s->pos] | (size_t) s->in[s->pos + 1] << 8;
    if ((len ^ 0xFFFFu) != (s->in[s->pos + 2] | (size_t) s->in[s->pos + 3] << 8)) return -1;
    s->pos += 4;
    if (s->in_len - s->pos < len || s->out_len - s->out_pos < len) return -1;
    memcpy(s->out + s->out_pos, s->in + s->pos, len);
    s->pos += len;
    s->out_pos += len;
    return 0;
}

int vkvm_inflate(uint8_t *out, size_t out_len, const uint8_t *in, size_t in_len,
                 size_t *in_used) {
    state s;
    int last;
    memset(&s, 0, sizeof s);
    s.in = in;
    s.in_len = in_len;
    s.out = out;
    s.out_len = out_len;
    do {
        int type, r;
        last = (int) getbits(&s, 1);
        type = (int) getbits(&s, 2);
        if (s.err) return -1;
        r = type == 0 ? stored_block(&s) : type == 1 ? fixed_block(&s)
          : type == 2 ? dynamic_block(&s) : -1;
        if (r < 0 || s.err) return -1;
    } while (!last);
    if (s.out_pos != out_len) return -1;
    if (in_used) *in_used = s.pos - (size_t) (s.nbits / 8);
    return 0;
}

uint32_t vkvm_adler32(uint32_t adler, const uint8_t *p, size_t n) {
    uint32_t a = adler & 0xFFFF, b = adler >> 16;
    while (n > 0) {
        size_t k = n < 5552 ? n : 5552;
        n -= k;
        while (k--) {
            a += *p++;
            b += a;
        }
        a %= 65521;
        b %= 65521;
    }
    return (b << 16) | a;
}

int vkvm_zlib_inflate(uint8_t *out, size_t out_len, const uint8_t *in, size_t in_len) {
    size_t used;
    uint32_t want;
    if (in_len < 6) return -1;
    /* CM 8 (deflate), window up to 32K, no preset dictionary, header checksum */
    if ((in[0] & 0x0F) != 8 || (in[0] >> 4) > 7 || (in[1] & 0x20)
        || ((in[0] << 8) | in[1]) % 31 != 0) {
        return -1;
    }
    if (vkvm_inflate(out, out_len, in + 2, in_len - 2, &used) < 0) return -1;
    if (in_len - 2 - used < 4) return -1;
    want = (uint32_t) in[2 + used] << 24 | (uint32_t) in[3 + used] << 16
         | (uint32_t) in[4 + used] << 8 | in[5 + used];
    return vkvm_adler32(1, out, out_len) == want ? 0 : -1;
}
