/*
 * micro3d: see vkvm_micro3d.h.
 */
#include "vkvm_micro3d.h"

#include <math.h>
#include <string.h>

/* ---- arena -------------------------------------------------------------------------------- */

void vkvm_m3d_arena_init(vkvm_m3d_arena *a, void *base, size_t size) {
    a->base = (uint8_t *) base;
    a->size = size;
    a->used = 0;
}

/*
 * 8-byte aligned. With a NULL base the request is counted and NULL returned, which the
 * loaders treat as "do not store".
 */
static void *arena_alloc(vkvm_m3d_arena *a, size_t n, int *err) {
    size_t at = (a->used + 7u) & ~(size_t) 7u;
    if (a->base == NULL) {
        a->used = at + n;
        return NULL;
    }
    if (at + n > a->size) {
        *err = VKVM_M3D_ERR_NOMEM;
        return NULL;
    }
    a->used = at + n;
    return a->base + at;
}

/* ---- reader: little-endian bytes, and an LSB-first bit stream ----------------------------- */

typedef struct {
    const uint8_t *p;
    size_t   len, pos;
    uint32_t cache;
    int      cached;
    int      err;
} reader;

static void rd_init(reader *r, const uint8_t *p, size_t len) {
    r->p = p;
    r->len = len;
    r->pos = 0;
    r->cache = 0;
    r->cached = 0;
    r->err = 0;
}

static int u8(reader *r) {
    if (r->pos >= r->len) {
        r->err = VKVM_M3D_ERR_TRUNCATED;
        return 0;
    }
    return r->p[r->pos++];
}

static int u16(reader *r) {
    int lo = u8(r);
    return lo | (u8(r) << 8);
}

static int s16(reader *r) {
    return (int16_t) (uint16_t) u16(r);
}

static int32_t s32(reader *r) {
    uint32_t v = (uint32_t) u16(r);
    v |= (uint32_t) u16(r) << 16;
    return (int32_t) v;
}

static void skip(reader *r, size_t n) {
    if (r->len - r->pos < n) {
        r->err = VKVM_M3D_ERR_TRUNCATED;
        r->pos = r->len;
        return;
    }
    r->pos += n;
}

/* The next n bits (n <= 24), least significant first within each byte. */
static uint32_t ubits(reader *r, int n) {
    uint32_t v;
    while (r->cached < n) {
        r->cache |= (uint32_t) u8(r) << r->cached;
        r->cached += 8;
    }
    v = n == 0 ? 0 : r->cache & ((1u << n) - 1u);
    r->cache = n >= 32 ? 0 : r->cache >> n;
    r->cached -= n;
    return v;
}

static int32_t sbits(reader *r, int n) {
    uint32_t v = ubits(r, n);
    if (n > 0 && (v & (1u << (n - 1)))) {
        v |= ~((1u << n) - 1u);
    }
    return (int32_t) v;
}

/* Drops the rest of the current byte: each section of a figure starts on a byte. */
static void align(reader *r) {
    r->cache = 0;
    r->cached = 0;
}

/* ---- figures (MBAC) ----------------------------------------------------------------------- */

typedef struct {
    int version, vfmt, nfmt, pfmt;
    int nv, t3, t4, nb, c3, c4, ntex, npat, ncol;
    size_t pattern_table;   /* offset of the version-5 pattern table */
} mbac_header;

static int read_header(reader *r, mbac_header *h) {
    if (u8(r) != 'M' || u8(r) != 'B') {
        return r->err ? r->err : VKVM_M3D_ERR_FORMAT;
    }
    h->version = u8(r);
    if (u8(r) != 0 || r->err) {
        return r->err ? r->err : VKVM_M3D_ERR_FORMAT;
    }
    if (h->version < 2 || h->version > 5) {
        return VKVM_M3D_ERR_VERSION;
    }
    if (h->version > 3) {
        int bfmt;
        h->vfmt = u8(r);
        h->nfmt = u8(r);
        h->pfmt = u8(r);
        bfmt = u8(r);
        if (bfmt != 1) {
            return VKVM_M3D_ERR_VERSION;
        }
    } else {
        h->vfmt = 1;
        h->nfmt = 0;
        h->pfmt = 1;
    }
    h->nv = u16(r);
    h->t3 = u16(r);
    h->t4 = u16(r);
    h->nb = u16(r);
    if (h->pfmt >= 3) {
        h->c3 = u16(r);
        h->c4 = u16(r);
        h->ntex = u16(r);
        h->npat = u16(r);
        h->ncol = u16(r);
    } else {
        h->c3 = h->c4 = h->ncol = 0;
        h->ntex = 1;
        h->npat = 1;
    }
    if (r->err) {
        return r->err;
    }
    if (h->vfmt < 1 || h->vfmt > 2 || h->nfmt < 0 || h->nfmt > 2
        || h->pfmt < 1 || h->pfmt > 3) {
        return VKVM_M3D_ERR_VERSION;
    }
    /* A pattern is one bit of a 32-bit mask, and the first means "always". */
    if (h->ntex < 1 || h->ntex > 16 || h->npat < 1 || h->npat > 32 || h->ncol > 256
        || h->nb < 1) {
        return VKVM_M3D_ERR_FORMAT;
    }
    h->pattern_table = r->pos;
    if (h->version == 5) {
        skip(r, (size_t) h->npat * (size_t) (h->ntex + 1) * 4u);
    }
    return r->err;
}

long vkvm_m3d_figure_bytes(const uint8_t *data, size_t len) {
    reader r;
    mbac_header h;
    int e;
    long n = 0;
    rd_init(&r, data, len);
    e = read_header(&r, &h);
    if (e) {
        return e;
    }
    n += 8 + (long) h.nv * 6;
    if (h.nfmt) n += 8 + (long) h.nv * 6;
    n += 8 + (long) h.nb * (long) sizeof(vkvm_m3d_bone);
    n += 8 + (long) (h.c3 + h.c4 + h.t3 + h.t4) * (long) sizeof(vkvm_m3d_poly);
    return n;
}

static void read_vertices(reader *r, const mbac_header *h, int16_t (*out)[3]) {
    int i = 0, k;
    if (h->vfmt == 1) {
        for (i = 0; i < h->nv; i++) {
            for (k = 0; k < 3; k++) out[i][k] = (int16_t) s16(r);
        }
        return;
    }
    /* Blocks of up to 64 vertices, each with its own coordinate width. */
    while (i < h->nv && !r->err) {
        static const int width[4] = { 8, 10, 13, 16 };
        uint32_t head = ubits(r, 8);
        int count = (int) (head & 63u) + 1;
        int w = width[head >> 6];
        if (count > h->nv - i) {
            r->err = VKVM_M3D_ERR_FORMAT;
            return;
        }
        while (count-- > 0) {
            for (k = 0; k < 3; k++) out[i][k] = (int16_t) sbits(r, w);
            i++;
        }
    }
}

/*
 * Normals have length 4096. In the packed form x and y are 7-bit signed values scaled by 64
 * and z is rebuilt from them with a sign bit; x = -64 instead selects one of six axis
 * directions. The order of those six is inferred, not documented.
 */
static void read_normals(reader *r, const mbac_header *h, int16_t (*out)[3]) {
    static const int16_t axis[6][3] = {
        { 4096, 0, 0 }, { 0, 4096, 0 }, { 0, 0, 4096 },
        { -4096, 0, 0 }, { 0, -4096, 0 }, { 0, 0, -4096 }
    };
    int i, k;
    for (i = 0; i < h->nv && !r->err; i++) {
        if (h->nfmt == 1) {
            for (k = 0; k < 3; k++) out[i][k] = (int16_t) s16(r);
            continue;
        }
        {
            int32_t x = sbits(r, 7);
            if (x == -64) {
                uint32_t dir = ubits(r, 3);
                if (dir > 5) {
                    r->err = VKVM_M3D_ERR_FORMAT;
                    return;
                }
                memcpy(out[i], axis[dir], sizeof axis[dir]);
            } else {
                int32_t y = sbits(r, 7) * 64, z;
                int32_t neg = (int32_t) ubits(r, 1);
                /* Each square is below 2^24, so the difference fits an int32. */
                int32_t zz = 4096 * 4096 - (x * 64) * (x * 64) - y * y;
                x *= 64;
                /* zz <= 4096^2 = 2^24, exact in a float. */
                z = zz > 0 ? (int32_t) (sqrtf((float) zz) + 0.5f) : 0;
                out[i][0] = (int16_t) x;
                out[i][1] = (int16_t) y;
                out[i][2] = (int16_t) (neg ? -z : z);
            }
        }
    }
}

static int check_indices(const vkvm_m3d_poly *p, int nv) {
    int k;
    for (k = 0; k < p->nverts; k++) {
        if (p->v[k] >= nv) return 0;
    }
    return 1;
}

/* Untextured polygons, which only polygon format 3 has. */
static void read_poly_c(reader *r, const mbac_header *h, vkvm_m3d_poly *out) {
    int mbits = u8(r), ibits = u8(r), cbits = u8(r), cidbits = u8(r), i, k;
    uint8_t colors[256][3];
    (void) u8(r);   /* unknown; zero in every file examined */
    if (mbits > 16 || ibits > 16 || cbits > 8 || cidbits > 8) {
        r->err = VKVM_M3D_ERR_FORMAT;
        return;
    }
    for (i = 0; i < h->ncol; i++) {
        for (k = 0; k < 3; k++) {
            uint32_t c = ubits(r, cbits);
            /* Stretch narrower components to 0..255. */
            colors[i][k] = (uint8_t) (cbits >= 8 || cbits == 0 ? c
                                      : c * 255u / ((1u << cbits) - 1u));
        }
    }
    for (i = 0; i < h->c3 + h->c4 && !r->err; i++) {
        vkvm_m3d_poly *p = &out[i];
        uint32_t cid;
        memset(p, 0, sizeof *p);
        /* The C attribute field has no transparency bit, so it sits one place lower. */
        p->flags = (uint16_t) ((ubits(r, mbits) << 1) & 0x76u);
        p->nverts = (uint8_t) (i < h->c3 ? 3 : 4);
        for (k = 0; k < p->nverts; k++) p->v[k] = (uint16_t) ubits(r, ibits);
        cid = ubits(r, cidbits);
        if (cid >= (uint32_t) h->ncol || !check_indices(p, h->nv)) {
            r->err = VKVM_M3D_ERR_FORMAT;
            return;
        }
        memcpy(p->rgb, colors[cid], 3);
    }
}

static void read_poly_t(reader *r, const mbac_header *h, vkvm_m3d_poly *out) {
    int n = h->t3 + h->t4, i, k, mbits = 0, ibits = 0, uvbits = 7;
    if (h->pfmt == 2) {
        mbits = u8(r);
        ibits = u8(r);
    } else if (h->pfmt == 3) {
        mbits = (int) ubits(r, 8);
        ibits = (int) ubits(r, 8);
        uvbits = (int) ubits(r, 8);
        (void) ubits(r, 8);     /* unknown; zero in every file examined */
    }
    if (mbits > 16 || ibits > 16 || uvbits > 8) {
        r->err = VKVM_M3D_ERR_FORMAT;
        return;
    }
    for (i = 0; i < n && !r->err; i++) {
        vkvm_m3d_poly *p = &out[i];
        memset(p, 0, sizeof *p);
        p->nverts = (uint8_t) (i < h->t3 ? 3 : 4);
        if (h->pfmt == 1) {
            /* Bit 1: transparent; bit 2: double-faced; bit 0 marks a quad. */
            int m = u16(r);
            p->flags = (uint16_t) (((m & 2) ? VKVM_M3D_POLY_TRANSPARENT : 0)
                                   | ((m & 4) ? VKVM_M3D_POLY_DOUBLE_FACE : 0));
            for (k = 0; k < p->nverts; k++) p->v[k] = (uint16_t) u16(r);
            for (k = 0; k < p->nverts; k++) {
                p->uv[k][0] = (uint8_t) u8(r);
                p->uv[k][1] = (uint8_t) u8(r);
            }
        } else {
            p->flags = (uint16_t) (ubits(r, mbits) & 0x77u);
            for (k = 0; k < p->nverts; k++) p->v[k] = (uint16_t) ubits(r, ibits);
            for (k = 0; k < p->nverts; k++) {
                p->uv[k][0] = (uint8_t) ubits(r, uvbits);
                p->uv[k][1] = (uint8_t) ubits(r, uvbits);
            }
        }
        p->flags |= VKVM_M3D_POLY_TEXTURED;
        if (!check_indices(p, h->nv)) {
            r->err = VKVM_M3D_ERR_FORMAT;
            return;
        }
    }
}

/*
 * Which pattern and texture each polygon belongs to. Version 5 stores, per pattern, the
 * number of C triangles and quads and then, per texture, the number of T triangles and
 * quads; polygons are stored grouped in that order. Earlier versions have one pattern and
 * one texture. The counts must add up to the totals.
 */
static int assign_patterns(const uint8_t *data, size_t len, const mbac_header *h,
                           vkvm_m3d_poly *polys) {
    reader r;
    int c3 = 0, c4 = h->c3, t3 = 0, t4 = h->t3, i, j, k;
    vkvm_m3d_poly *tp = polys + h->c3 + h->c4;
    if (h->version != 5) {
        return VKVM_M3D_OK;     /* pattern 0, texture 0: what the loaders left */
    }
    rd_init(&r, data, len);
    r.pos = h->pattern_table;
    for (i = 0; i < h->npat; i++) {
        uint32_t bit = i == 0 ? 0 : 1u << i;
        int n3 = u16(&r), n4 = u16(&r);
        if (c3 + n3 > h->c3 || c4 + n4 > h->c3 + h->c4) return VKVM_M3D_ERR_FORMAT;
        for (k = 0; k < n3; k++) polys[c3++].pattern = bit;
        for (k = 0; k < n4; k++) polys[c4++].pattern = bit;
        for (j = 0; j < h->ntex; j++) {
            n3 = u16(&r);
            n4 = u16(&r);
            if (t3 + n3 > h->t3 || t4 + n4 > h->t3 + h->t4) return VKVM_M3D_ERR_FORMAT;
            for (k = 0; k < n3; k++, t3++) { tp[t3].pattern = bit; tp[t3].texture = (uint8_t) j; }
            for (k = 0; k < n4; k++, t4++) { tp[t4].pattern = bit; tp[t4].texture = (uint8_t) j; }
        }
    }
    if (r.err) return r.err;
    if (c3 != h->c3 || c4 != h->c3 + h->c4 || t3 != h->t3 || t4 != h->t3 + h->t4) {
        return VKVM_M3D_ERR_FORMAT;
    }
    return VKVM_M3D_OK;
}

int vkvm_m3d_figure_load(vkvm_m3d_figure *fig, const uint8_t *data, size_t len,
                         vkvm_m3d_arena *arena) {
    reader r;
    mbac_header h;
    int e = 0, i, k, total;
    size_t mark = arena->used;

    memset(fig, 0, sizeof *fig);
    rd_init(&r, data, len);
    e = read_header(&r, &h);
    if (e) return e;
    if (arena->base == NULL) {
        return VKVM_M3D_ERR_FORMAT;     /* use vkvm_m3d_figure_bytes() to size an arena */
    }

    fig->version = h.version;
    fig->num_vertices = h.nv;
    fig->num_bones = h.nb;
    fig->num_polys = h.c3 + h.c4 + h.t3 + h.t4;
    fig->num_textures = h.ntex;
    fig->num_patterns = h.npat;
    fig->vertices = (int16_t (*)[3]) arena_alloc(arena, (size_t) h.nv * 6u, &e);
    if (h.nfmt) fig->normals = (int16_t (*)[3]) arena_alloc(arena, (size_t) h.nv * 6u, &e);
    fig->bones = (vkvm_m3d_bone *) arena_alloc(arena, (size_t) h.nb * sizeof(vkvm_m3d_bone), &e);
    fig->polys = (vkvm_m3d_poly *) arena_alloc(arena,
                                               (size_t) fig->num_polys * sizeof(vkvm_m3d_poly), &e);
    if (e) goto fail;

    read_vertices(&r, &h, fig->vertices);
    align(&r);
    if (h.nfmt) {
        read_normals(&r, &h, fig->normals);
        align(&r);
    }
    if (h.c3 + h.c4) read_poly_c(&r, &h, fig->polys);
    if (h.t3 + h.t4 && !r.err) read_poly_t(&r, &h, fig->polys + h.c3 + h.c4);
    align(&r);
    if (r.err) { e = r.err; goto fail; }
    e = assign_patterns(data, len, &h, fig->polys);
    if (e) goto fail;

    total = 0;
    for (i = 0; i < h.nb; i++) {
        vkvm_m3d_bone *b = &fig->bones[i];
        b->nverts = (uint16_t) u16(&r);
        b->parent = (int16_t) s16(&r);
        for (k = 0; k < 12; k++) {
            int v = s16(&r);
            /* Rotation is 4.12 fixed point; translation is in model units. */
            b->m[k] = (k & 3) == 3 ? (float) v : (float) v / 4096.0f;
        }
        /* Parents come first, so one pass in order composes the hierarchy. */
        if (b->parent < -1 || b->parent >= i) { e = VKVM_M3D_ERR_FORMAT; goto fail; }
        total += b->nverts;
    }
    if (r.err) { e = r.err; goto fail; }
    if (total != h.nv) { e = VKVM_M3D_ERR_FORMAT; goto fail; }
    /* Versions 4 and 5 end with a 20-byte signature block, which is not checked. */
    return VKVM_M3D_OK;

fail:
    arena->used = mark;
    memset(fig, 0, sizeof *fig);
    return e;
}

/* ---- action tables (MTRA) ----------------------------------------------------------------- */

static void read_track3(reader *r, vkvm_m3d_track3 *t, vkvm_m3d_arena *a, int *e) {
    int i, k;
    t->count = (uint16_t) u16(r);
    t->keys = (uint16_t *) arena_alloc(a, (size_t) t->count * 2u, e);
    t->v = (int16_t (*)[3]) arena_alloc(a, (size_t) t->count * 6u, e);
    for (i = 0; i < t->count && !r->err; i++) {
        int key = u16(r);
        if (t->keys) t->keys[i] = (uint16_t) key;
        for (k = 0; k < 3; k++) {
            int v = s16(r);
            if (t->v) t->v[i][k] = (int16_t) v;
        }
    }
}

static void read_track1(reader *r, vkvm_m3d_track1 *t, vkvm_m3d_arena *a, int *e) {
    int i;
    t->count = (uint16_t) u16(r);
    t->keys = (uint16_t *) arena_alloc(a, (size_t) t->count * 2u, e);
    t->v = (int16_t *) arena_alloc(a, (size_t) t->count * 2u, e);
    for (i = 0; i < t->count && !r->err; i++) {
        int key = u16(r), v = s16(r);
        if (t->keys) { t->keys[i] = (uint16_t) key; t->v[i] = (int16_t) v; }
    }
}

/* A track of one entry with key 0, for the values types 3 store once for all frames. */
static void const_track3(reader *r, vkvm_m3d_track3 *t, vkvm_m3d_arena *a, int *e) {
    int k;
    t->count = 1;
    t->keys = (uint16_t *) arena_alloc(a, 2u, e);
    t->v = (int16_t (*)[3]) arena_alloc(a, 6u, e);
    if (t->keys) t->keys[0] = 0;
    for (k = 0; k < 3; k++) {
        int v = s16(r);
        if (t->v) t->v[0][k] = (int16_t) v;
    }
}

static void const_track1(reader *r, vkvm_m3d_track1 *t, vkvm_m3d_arena *a, int *e) {
    int v;
    t->count = 1;
    t->keys = (uint16_t *) arena_alloc(a, 2u, e);
    t->v = (int16_t *) arena_alloc(a, 2u, e);
    v = s16(r);
    if (t->keys) { t->keys[0] = 0; t->v[0] = (int16_t) v; }
}

/*
 * Bone action types, from the layout of the data:
 *   0 a fixed 3x4 matrix          1 identity
 *   2 translate, scale, rotate and roll tracks
 *   3 fixed translation, rotate track, fixed roll
 *   4 rotate and roll tracks      5 rotate track
 *   6 translate, rotate and roll tracks
 */
int vkvm_m3d_actions_load(vkvm_m3d_actions *act, const uint8_t *data, size_t len,
                          vkvm_m3d_arena *arena) {
    reader r;
    int e = 0, i, b, k;
    size_t mark = arena->used;
    int store = arena->base != NULL;

    memset(act, 0, sizeof *act);
    rd_init(&r, data, len);
    if (u8(&r) != 'M' || u8(&r) != 'T') return r.err ? r.err : VKVM_M3D_ERR_FORMAT;
    act->version = u8(&r);
    if (u8(&r) != 0 || r.err) return r.err ? r.err : VKVM_M3D_ERR_FORMAT;
    if (act->version < 2 || act->version > 5) return VKVM_M3D_ERR_VERSION;
    act->num_actions = u16(&r);
    act->num_bones = u16(&r);
    skip(&r, 8 * 2 + 4);    /* bone counts per type and a size hint, not needed here */
    if (r.err) return r.err;

    act->actions = (vkvm_m3d_action *) arena_alloc(
        arena, (size_t) act->num_actions * sizeof(vkvm_m3d_action), &e);
    for (i = 0; i < act->num_actions && !r.err && !e; i++) {
        vkvm_m3d_action tmp, *a = store ? &act->actions[i] : &tmp;
        memset(a, 0, sizeof *a);
        a->keyframes = (uint16_t) u16(&r);
        a->bones = (vkvm_m3d_bone_action *) arena_alloc(
            arena, (size_t) act->num_bones * sizeof(vkvm_m3d_bone_action), &e);
        for (b = 0; b < act->num_bones && !r.err && !e; b++) {
            vkvm_m3d_bone_action btmp, *ba = store ? &a->bones[b] : &btmp;
            memset(ba, 0, sizeof *ba);
            ba->type = (uint8_t) u8(&r);
            switch (ba->type) {
            case 0:
                for (k = 0; k < 12; k++) {
                    int v = s16(&r);
                    ba->m[k] = (k & 3) == 3 ? (float) v : (float) v / 4096.0f;
                }
                break;
            case 1:
                break;
            case 2:
                read_track3(&r, &ba->translate, arena, &e);
                read_track3(&r, &ba->scale, arena, &e);
                read_track3(&r, &ba->rotate, arena, &e);
                read_track1(&r, &ba->roll, arena, &e);
                break;
            case 3:
                const_track3(&r, &ba->translate, arena, &e);
                read_track3(&r, &ba->rotate, arena, &e);
                const_track1(&r, &ba->roll, arena, &e);
                break;
            case 4:
                read_track3(&r, &ba->rotate, arena, &e);
                read_track1(&r, &ba->roll, arena, &e);
                break;
            case 5:
                read_track3(&r, &ba->rotate, arena, &e);
                break;
            case 6:
                read_track3(&r, &ba->translate, arena, &e);
                read_track3(&r, &ba->rotate, arena, &e);
                read_track1(&r, &ba->roll, arena, &e);
                break;
            default:
                e = VKVM_M3D_ERR_VERSION;
                break;
            }
        }
        if (act->version >= 5 && !r.err && !e) {
            a->num_dynamic = (uint16_t) u16(&r);
            a->dynamic_frame = (uint16_t *) arena_alloc(arena, (size_t) a->num_dynamic * 2u, &e);
            a->dynamic_pattern = (uint32_t *) arena_alloc(arena, (size_t) a->num_dynamic * 4u, &e);
            for (k = 0; k < a->num_dynamic && !r.err; k++) {
                int f = u16(&r);
                int32_t p = s32(&r);
                if (a->dynamic_frame) {
                    a->dynamic_frame[k] = (uint16_t) f;
                    a->dynamic_pattern[k] = (uint32_t) p;
                }
            }
        }
    }
    if (!e && r.err) e = r.err;
    if (e) {
        if (store) arena->used = mark;
        memset(act, 0, sizeof *act);
        return e;
    }
    if (!store) act->actions = NULL;
    return VKVM_M3D_OK;
}

/* ---- textures (BMP) ----------------------------------------------------------------------- */

static int is_pow2(long v) {
    return v > 0 && (v & (v - 1)) == 0;
}

static int log2i(long v) {
    int n = 0;
    while ((1L << n) < v) n++;
    return n;
}

int vkvm_m3d_bmp_load(vkvm_s3d_texture *tex, const uint8_t *data, size_t len,
                      vkvm_m3d_arena *arena) {
    reader r;
    long w, h, row;
    int bpp, hdr, top_down = 0, e = 0, x, y, ncolors, entry;
    int32_t raster;
    uint8_t *texels;
    uint16_t *pal;
    size_t pal_at;

    rd_init(&r, data, len);
    if (u8(&r) != 'B' || u8(&r) != 'M') return r.err ? r.err : VKVM_M3D_ERR_FORMAT;
    skip(&r, 8);
    raster = s32(&r);
    hdr = (int) s32(&r);
    if (hdr == 12) {
        w = u16(&r);
        h = u16(&r);
        (void) u16(&r);
        bpp = u16(&r);
        entry = 3;
        ncolors = 256;
    } else if (hdr >= 40) {
        int32_t sh, comp, used;
        w = s32(&r);
        sh = s32(&r);
        (void) u16(&r);
        bpp = u16(&r);
        comp = s32(&r);
        skip(&r, 12);
        used = s32(&r);
        if (comp != 0) return VKVM_M3D_ERR_UNSUPPORTED;
        if (sh < 0) { top_down = 1; sh = -sh; }
        h = sh;
        entry = 4;
        ncolors = used > 0 && used <= 256 ? (int) used : 256;
    } else {
        return VKVM_M3D_ERR_FORMAT;
    }
    if (r.err) return r.err;
    if (bpp != 8) return VKVM_M3D_ERR_UNSUPPORTED;
    if (!is_pow2(w) || !is_pow2(h) || w > 256 || h > 256) return VKVM_M3D_ERR_UNSUPPORTED;

    row = (w + 3) & ~3L;
    pal_at = 14u + (size_t) hdr;
    if (raster < 0 || (size_t) raster + (size_t) (row * h) > len
        || pal_at + (size_t) (ncolors * entry) > len) {
        return VKVM_M3D_ERR_TRUNCATED;
    }

    texels = (uint8_t *) arena_alloc(arena, (size_t) (w * h), &e);
    pal = (uint16_t *) arena_alloc(arena, 512u, &e);
    if (e) return e;
    if (!texels) return VKVM_M3D_OK;   /* counting only */
    memset(pal, 0, 512u);
    for (x = 0; x < ncolors; x++) {
        const uint8_t *c = data + pal_at + (size_t) (x * entry);   /* B, G, R */
        pal[x] = VKVM_S3D_RGB565(c[2], c[1], c[0]);
    }
    for (y = 0; y < h; y++) {
        long src_row = top_down ? y : h - 1 - y;
        memcpy(texels + y * w, data + raster + src_row * row, (size_t) w);
    }
    tex->texels = texels;
    tex->palette = pal;
    tex->format = VKVM_S3D_TEX_INDEX8;
    tex->log2_w = (uint8_t) log2i(w);
    tex->log2_h = (uint8_t) log2i(h);
    return VKVM_M3D_OK;
}

/* ---- posing ------------------------------------------------------------------------------- */

/* a = a * b, both 3x4 affine (an implicit 0 0 0 1 bottom row). */
static void affine_mul(float *out, const float *a, const float *b) {
    float t[12];
    int i, j;
    for (i = 0; i < 3; i++) {
        for (j = 0; j < 4; j++) {
            t[i * 4 + j] = a[i * 4] * b[j] + a[i * 4 + 1] * b[4 + j] + a[i * 4 + 2] * b[8 + j]
                         + (j == 3 ? a[i * 4 + 3] : 0.0f);
        }
    }
    memcpy(out, t, sizeof t);
}

static void identity12(float *m) {
    memset(m, 0, 12 * sizeof(float));
    m[0] = m[5] = m[10] = 1.0f;
}

/* Linear interpolation in a track at fractional frame f, held at both ends. */
static void sample3(const vkvm_m3d_track3 *t, float f, float out[3]) {
    int i, k;
    if (t->count == 0) {
        out[0] = out[1] = out[2] = 0.0f;
        return;
    }
    if (f <= (float) t->keys[0] || t->count == 1) {
        for (k = 0; k < 3; k++) out[k] = t->v[0][k];
        return;
    }
    for (i = 1; i < t->count; i++) {
        if (f < (float) t->keys[i]) {
            float a = (float) t->keys[i - 1], b = (float) t->keys[i];
            float s = (f - a) / (b - a);
            for (k = 0; k < 3; k++) {
                out[k] = (float) t->v[i - 1][k] + ((float) t->v[i][k] - t->v[i - 1][k]) * s;
            }
            return;
        }
    }
    for (k = 0; k < 3; k++) out[k] = t->v[t->count - 1][k];
}

static float sample1(const vkvm_m3d_track1 *t, float f) {
    int i;
    if (t->count == 0) return 0.0f;
    if (f <= (float) t->keys[0] || t->count == 1) return t->v[0];
    for (i = 1; i < t->count; i++) {
        if (f < (float) t->keys[i]) {
            float a = (float) t->keys[i - 1], b = (float) t->keys[i];
            return (float) t->v[i - 1] + ((float) t->v[i] - t->v[i - 1]) * (f - a) / (b - a);
        }
    }
    return t->v[t->count - 1];
}

/*
 * The rotation that turns the bone's z axis to direction d (by the shortest arc), so that
 * the third column of the result is d normalised. Opposite to z it is a half turn about x.
 */
static void aim_z(float *m, float dx, float dy, float dz) {
    float len = sqrtf(dx * dx + dy * dy + dz * dz), xx, yy, k;
    if (len == 0.0f) {
        return;     /* no direction: keep the rotation already there */
    }
    dx /= len; dy /= len; dz /= len;
    xx = dx * dx;
    yy = dy * dy;
    if (xx + yy > 0.0f) {
        k = (1.0f - dz) / (xx + yy);
        m[0] = dz + yy * k;  m[1] = -dx * dy * k;  m[2] = dx;
        m[4] = -dx * dy * k; m[5] = dz + xx * k;   m[6] = dy;
        m[8] = -dx;          m[9] = -dy;           m[10] = dz;
    } else {
        m[0] = 1.0f; m[1] = 0.0f; m[2] = 0.0f;
        m[4] = 0.0f; m[5] = dz;   m[6] = 0.0f;
        m[8] = 0.0f; m[9] = 0.0f; m[10] = dz;
    }
}

/* m = m * rotation about z by a (4096 to a turn). */
static void roll_z(float *m, float a) {
    float rad = a * (6.28318530718f / 4096.0f), c = cosf(rad), s = sinf(rad);
    int i;
    for (i = 0; i < 3; i++) {
        float x = m[i * 4], y = m[i * 4 + 1];
        m[i * 4] = x * c + y * s;
        m[i * 4 + 1] = y * c - x * s;
    }
}

static void bone_action(const vkvm_m3d_bone_action *ba, float f, float *m) {
    float v[3];
    identity12(m);
    switch (ba->type) {
    case 0:
        memcpy(m, ba->m, sizeof ba->m);
        return;
    case 1:
        return;
    default:
        break;
    }
    if (ba->translate.count) {
        sample3(&ba->translate, f, v);
        m[3] = v[0]; m[7] = v[1]; m[11] = v[2];
    }
    if (ba->rotate.count) {
        sample3(&ba->rotate, f, v);
        aim_z(m, v[0], v[1], v[2]);
    }
    if (ba->roll.count) {
        roll_z(m, sample1(&ba->roll, f));
    }
    if (ba->type == 2 && ba->scale.count) {
        int i;
        sample3(&ba->scale, f, v);
        for (i = 0; i < 3; i++) {
            m[i * 4] *= v[0] / 4096.0f;
            m[i * 4 + 1] *= v[1] / 4096.0f;
            m[i * 4 + 2] *= v[2] / 4096.0f;
        }
    }
}

void vkvm_m3d_pose(const vkvm_m3d_figure *fig, const vkvm_m3d_actions *act, int action,
                   int32_t frame, float (*out)[12]) {
    const vkvm_m3d_action *a = NULL;
    float f = (float) frame / 65536.0f;
    int i;
    if (act && act->actions && action >= 0 && action < act->num_actions) {
        a = &act->actions[action];
    }
    for (i = 0; i < fig->num_bones; i++) {
        const vkvm_m3d_bone *b = &fig->bones[i];
        if (b->parent >= 0) {
            affine_mul(out[i], out[b->parent], b->m);
        } else {
            memcpy(out[i], b->m, sizeof b->m);
        }
        if (a && i < act->num_bones) {
            float m[12];
            bone_action(&a->bones[i], f, m);
            affine_mul(out[i], out[i], m);
        }
    }
}

/* The last pattern change at or before the frame (inferred from how games use it). */
uint32_t vkvm_m3d_action_pattern(const vkvm_m3d_actions *act, int action, int32_t frame) {
    const vkvm_m3d_action *a;
    uint32_t p = 0;
    int i, f = frame >> 16;
    if (!act || !act->actions || action < 0 || action >= act->num_actions) return 0;
    a = &act->actions[action];
    for (i = 0; i < a->num_dynamic; i++) {
        if (a->dynamic_frame[i] <= f) p = a->dynamic_pattern[i];
    }
    return p;
}

void vkvm_m3d_skin(const vkvm_m3d_figure *fig, const float (*bones)[12],
                   float (*xyz)[3], float (*nrm)[3]) {
    int b, j, v = 0;
    for (b = 0; b < fig->num_bones; b++) {
        const float *m = bones[b];
        for (j = 0; j < fig->bones[b].nverts; j++, v++) {
            float x = fig->vertices[v][0], y = fig->vertices[v][1], z = fig->vertices[v][2];
            xyz[v][0] = m[0] * x + m[1] * y + m[2] * z + m[3];
            xyz[v][1] = m[4] * x + m[5] * y + m[6] * z + m[7];
            xyz[v][2] = m[8] * x + m[9] * y + m[10] * z + m[11];
            if (nrm && fig->normals) {
                x = fig->normals[v][0] / 4096.0f;
                y = fig->normals[v][1] / 4096.0f;
                z = fig->normals[v][2] / 4096.0f;
                nrm[v][0] = m[0] * x + m[1] * y + m[2] * z;
                nrm[v][1] = m[4] * x + m[5] * y + m[6] * z;
                nrm[v][2] = m[8] * x + m[9] * y + m[10] * z;
            }
        }
    }
}

/* ---- drawing ------------------------------------------------------------------------------ */

static float shade(const vkvm_m3d_render *r, const float *n) {
    float l, d;
    if (!n) return 1.0f;
    l = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    d = l > 0.0f ? (n[0] * r->light_dir[0] + n[1] * r->light_dir[1]
                    + n[2] * r->light_dir[2]) / l : 0.0f;
    if (d < 0.0f) d = 0.0f;
    d = r->ambient + r->diffuse * d;
    return d > 1.0f ? 1.0f : d;
}

long vkvm_m3d_draw(const vkvm_s3d_target *t, const vkvm_s3d_state *base,
                   const vkvm_m3d_figure *fig, const float (*xyz)[3], const float (*nrm)[3],
                   const vkvm_m3d_render *r) {
    static const uint8_t blend_of[4] = {
        VKVM_S3D_BLEND_REPLACE, VKVM_S3D_BLEND_HALF, VKVM_S3D_BLEND_ADD, VKVM_S3D_BLEND_SUB
    };
    long drawn = 0;
    int i, k;
    for (i = 0; i < fig->num_polys; i++) {
        const vkvm_m3d_poly *p = &fig->polys[i];
        vkvm_s3d_state s = *base;
        vkvm_s3d_vertex v[4];
        int textured = (p->flags & VKVM_M3D_POLY_TEXTURED) != 0;
        int lit = r->lighting && nrm && (r->lighting_override != 0
                 ? r->lighting_override > 0 : (p->flags & VKVM_M3D_POLY_LIGHTING) != 0);
        unsigned blend = (p->flags & VKVM_M3D_POLY_BLEND_MASK) >> 1;
        if (r->blend_override >= 1 && r->blend_override <= 4)
            blend = (unsigned) r->blend_override - 1;

        if (p->pattern != 0 && (p->pattern & r->pattern) == 0) continue;

        s.flags = VKVM_S3D_PERSPECTIVE | VKVM_S3D_GOURAUD
                | (r->depth ? VKVM_S3D_DEPTH_TEST | VKVM_S3D_DEPTH_WRITE : 0);
        s.cull = (r->cull && !(p->flags & VKVM_M3D_POLY_DOUBLE_FACE))
               ? VKVM_S3D_CULL_BACK : VKVM_S3D_CULL_NONE;
        s.blend = r->semi_transparent ? blend_of[blend]
                                      : VKVM_S3D_BLEND_REPLACE;
        s.texture = NULL;
        if (textured && r->textures && p->texture < r->num_textures
            && r->textures[p->texture].texels) {
            s.texture = &r->textures[p->texture];
            if (lit) s.flags |= VKVM_S3D_MODULATE;
            if ((p->flags & VKVM_M3D_POLY_TRANSPARENT)
                && s.texture->format == VKVM_S3D_TEX_INDEX8) {
                s.flags |= VKVM_S3D_COLOR_KEY;
            }
        }

        for (k = 0; k < p->nverts; k++) {
            const float *q = xyz[p->v[k]];
            float l = lit ? shade(r, nrm[p->v[k]]) : 1.0f;
            vkvm_s3d_transform(r->mvp, q[0], q[1], q[2], &v[k]);
            v[k].u = (float) p->uv[k][0];
            v[k].v = (float) p->uv[k][1];
            if (textured) {
                /* Without a texture to show, draw the polygon mid-grey rather than skip it. */
                uint8_t g = (uint8_t) (l * (s.texture ? 255.0f : 160.0f));
                v[k].r = v[k].g = v[k].b = g;
            } else {
                v[k].r = (uint8_t) (p->rgb[0] * l);
                v[k].g = (uint8_t) (p->rgb[1] * l);
                v[k].b = (uint8_t) (p->rgb[2] * l);
            }
        }
        /*
         * Stored front faces run counter-clockwise on a screen whose y points down, the
         * opposite of soft3d's front, so each triangle is handed over reversed. This is a
         * property of the data under any proper (unmirrored) view: established on real
         * figures, where with the stored order back-face culling and the depth test
         * disagree about which side faces the eye. A matrix that mirrors the picture swaps
         * front and back again.
         */
        drawn += vkvm_s3d_triangle(t, &s, &v[0], &v[2], &v[1]);
        if (p->nverts == 4) {
            drawn += vkvm_s3d_triangle(t, &s, &v[2], &v[3], &v[1]);
        }
    }
    return drawn;
}
