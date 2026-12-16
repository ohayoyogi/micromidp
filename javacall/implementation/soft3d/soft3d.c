/*
 * soft3d: see vkvm_soft3d.h for what this is and the decisions behind it.
 */
#include "vkvm_soft3d.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

/* A vertex once everything is a float, which is what clipping interpolates. */
typedef struct {
    float x, y, z, w;
    float u, v;
    float r, g, b;
} cvert;

/* A vertex in screen space, ready for setup. */
typedef struct {
    float sx, sy;       /* pixels */
    float sz;           /* depth, 0..1 */
    float q;            /* 1/w */
    float uq, vq;       /* u/w, v/w */
    float u, v;         /* affine texture coordinates */
    float r, g, b;
} svert;

/*
 * Clipping against near (z >= -w), far (z <= w) and w >= W_MIN turns a triangle into a
 * polygon of at most 3 + 3 vertices.
 */
#define MAX_POLY 9
#define W_MIN    1e-5f

/* Values handed to int32 fixed point are clamped to this many units first. */
#define TEX_LIMIT 32000.0f

/* ---- clipping --------------------------------------------------------------------------- */

static float plane_dist(const cvert *v, int plane) {
    switch (plane) {
    case 0:  return v->z + v->w;        /* near */
    case 1:  return v->w - v->z;        /* far */
    default: return v->w - W_MIN;       /* in front of the eye, so 1/w exists */
    }
}

static void lerp_vert(cvert *o, const cvert *a, const cvert *b, float t) {
    o->x = a->x + (b->x - a->x) * t;
    o->y = a->y + (b->y - a->y) * t;
    o->z = a->z + (b->z - a->z) * t;
    o->w = a->w + (b->w - a->w) * t;
    o->u = a->u + (b->u - a->u) * t;
    o->v = a->v + (b->v - a->v) * t;
    o->r = a->r + (b->r - a->r) * t;
    o->g = a->g + (b->g - a->g) * t;
    o->b = a->b + (b->b - a->b) * t;
}

/* Sutherland-Hodgman against one plane. Returns the new vertex count. */
static int clip_plane(cvert *out, const cvert *in, int n, int plane) {
    int i, m = 0;
    for (i = 0; i < n; i++) {
        const cvert *a = &in[i];
        const cvert *b = &in[(i + 1) % n];
        float da = plane_dist(a, plane);
        float db = plane_dist(b, plane);
        if (da >= 0.0f) {
            out[m++] = *a;
        }
        if ((da >= 0.0f) != (db >= 0.0f)) {
            lerp_vert(&out[m++], a, b, da / (da - db));
        }
    }
    return m;
}

/* ---- pixels ----------------------------------------------------------------------------- */

static uint16_t blend(uint16_t dst, uint16_t src, int mode, int alpha) {
    int dr, dg, db, sr, sg, sb;
    if (mode == VKVM_S3D_BLEND_REPLACE) {
        return src;
    }
    /* In 565 units: r and b 0..31, g 0..63. */
    dr = dst >> 11; dg = (dst >> 5) & 63; db = dst & 31;
    sr = src >> 11; sg = (src >> 5) & 63; sb = src & 31;
    switch (mode) {
    case VKVM_S3D_BLEND_HALF:
        dr = (dr + sr) >> 1; dg = (dg + sg) >> 1; db = (db + sb) >> 1;
        break;
    case VKVM_S3D_BLEND_ADD:
        dr += sr; dg += sg; db += sb;
        if (dr > 31) dr = 31;
        if (dg > 63) dg = 63;
        if (db > 31) db = 31;
        break;
    case VKVM_S3D_BLEND_SUB:
        dr -= sr; dg -= sg; db -= sb;
        if (dr < 0) dr = 0;
        if (dg < 0) dg = 0;
        if (db < 0) db = 0;
        break;
    default: /* ALPHA */
        dr += ((sr - dr) * alpha) / 255;
        dg += ((sg - dg) * alpha) / 255;
        db += ((sb - db) * alpha) / 255;
        break;
    }
    return (uint16_t) ((dr << 11) | (dg << 5) | db);
}

/* texel (565) * colour (0..255 each), keeping 565. */
static uint16_t modulate(uint16_t t, int r, int g, int b) {
    int tr = t >> 11, tg = (t >> 5) & 63, tb = t & 31;
    tr = (tr * (r + 1)) >> 8;
    tg = (tg * (g + 1)) >> 8;
    tb = (tb * (b + 1)) >> 8;
    return (uint16_t) ((tr << 11) | (tg << 5) | tb);
}

static int32_t to_fixed16(float f) {
    if (f > TEX_LIMIT) f = TEX_LIMIT;
    if (f < -TEX_LIMIT) f = -TEX_LIMIT;
    return (int32_t) floorf(f * 65536.0f);
}

/* ---- triangle setup and spans ----------------------------------------------------------- */

/* Gradient of one attribute over the screen: value = base + dx * (x - x0) + dy * (y - y0). */
typedef struct {
    float base, dx, dy;
} grad;

static void make_grad(grad *g, float a0, float a1, float a2,
                      const svert *v0, const svert *v1, const svert *v2, float inv_area) {
    float e1x = v1->sx - v0->sx, e1y = v1->sy - v0->sy;
    float e2x = v2->sx - v0->sx, e2y = v2->sy - v0->sy;
    g->base = a0;
    g->dx = ((a1 - a0) * e2y - (a2 - a0) * e1y) * inv_area;
    g->dy = ((a2 - a0) * e1x - (a1 - a0) * e2x) * inv_area;
}

static float at(const grad *g, float dx, float dy) {
    return g->base + g->dx * dx + g->dy * dy;
}

/*
 * x where the edge from p (upper) to q (lower) crosses row centre yc. Always computed from
 * the upper vertex with the same operands, so two triangles sharing an edge get the same
 * float and the fill rule leaves no gap and no double cover.
 */
static float edge_x(const svert *p, const svert *q, float yc) {
    return p->sx + (yc - p->sy) * (q->sx - p->sx) / (q->sy - p->sy);
}

typedef struct {
    const vkvm_s3d_target *t;
    const vkvm_s3d_state  *s;
    uint16_t flat;          /* colour when neither textured nor Gouraud */
    grad z, q, uq, vq, u, v, r, g, b;
    float ox, oy;           /* origin of the gradients */
    int   clip_x0, clip_x1; /* span clamp, half-open */
} setup;

static long draw_span(const setup *st, int y, int x0, int x1) {
    const vkvm_s3d_state *s = st->s;
    const vkvm_s3d_texture *tex = s->texture;
    uint32_t flags = s->flags;
    uint16_t *crow = st->t->color + (long) y * st->t->stride;
    uint16_t *zrow = st->t->depth ? st->t->depth + (long) y * st->t->stride : NULL;
    int depth_test = zrow && (flags & VKVM_S3D_DEPTH_TEST);
    int depth_write = zrow && (flags & VKVM_S3D_DEPTH_WRITE);
    int gouraud = (flags & VKVM_S3D_GOURAUD) != 0;
    int persp = (flags & VKVM_S3D_PERSPECTIVE) != 0;
    float px = (float) x0 + 0.5f - st->ox;
    float py = (float) y + 0.5f - st->oy;
    long drawn = 0;
    int32_t z, dz, r = 0, dr = 0, g = 0, dg = 0, b = 0, db = 0;
    int32_t u = 0, du = 0, v = 0, dv = 0;
    int32_t wmask = 0, hmask = 0;
    int x, seg_end = x0;

    /* Depth in 0..65535 with 14 fractional bits: 65535 << 14 still fits in int32. */
    z  = (int32_t) (at(&st->z, px, py) * (65535.0f * 16384.0f));
    dz = (int32_t) (st->z.dx * (65535.0f * 16384.0f));
    if (gouraud) {
        r = (int32_t) (at(&st->r, px, py) * 65536.0f); dr = (int32_t) (st->r.dx * 65536.0f);
        g = (int32_t) (at(&st->g, px, py) * 65536.0f); dg = (int32_t) (st->g.dx * 65536.0f);
        b = (int32_t) (at(&st->b, px, py) * 65536.0f); db = (int32_t) (st->b.dx * 65536.0f);
    }
    if (tex) {
        wmask = (1 << tex->log2_w) - 1;
        hmask = (1 << tex->log2_h) - 1;
        if (!persp) {
            u = to_fixed16(at(&st->u, px, py)); du = to_fixed16(st->u.dx);
            v = to_fixed16(at(&st->v, px, py)); dv = to_fixed16(st->v.dx);
        }
    }

    for (x = x0; x < x1; x++) {
        uint16_t c;
        int32_t zi;

        if (tex && persp && x == seg_end) {
            int n = x1 - x < VKVM_S3D_SPAN ? x1 - x : VKVM_S3D_SPAN;
            float ax = (float) x + 0.5f - st->ox;
            float q0 = at(&st->q, ax, py), q1, bx;
            u = to_fixed16(at(&st->uq, ax, py) / q0);
            v = to_fixed16(at(&st->vq, ax, py) / q0);
            du = dv = 0;

            /* Use covered pixel centres only. Subdivide steep gradients where
             * a linear approximation would poorly match the rational UV curve. */
            while (n > 1) {
                bx = ax + (float) (n - 1);
                q1 = at(&st->q, bx, py);
                if (q1 > 0.0f && q1 <= q0 * 1.125f && q0 <= q1 * 1.125f) {
                    int32_t u1 = to_fixed16(at(&st->uq, bx, py) / q1);
                    int32_t v1 = to_fixed16(at(&st->vq, bx, py) / q1);
                    du = ((int64_t) u1 - u) / (n - 1);
                    dv = ((int64_t) v1 - v) / (n - 1);
                    break;
                }
                n /= 2;
            }
            seg_end = x + n;
        }

        zi = z >> 14;
        if (zi < 0) zi = 0;
        if (zi > 0xFFFF) zi = 0xFFFF;
        if (depth_test && zi > zrow[x]) {
            goto next;
        }

        if (tex) {
            int tu = u >> 16, tv = v >> 16;
            if (flags & VKVM_S3D_TEX_CLAMP) {
                tu = tu < 0 ? 0 : (tu > wmask ? wmask : tu);
                tv = tv < 0 ? 0 : (tv > hmask ? hmask : tv);
            } else {
                tu &= wmask;
                tv &= hmask;
            }
            if (tex->format == VKVM_S3D_TEX_INDEX8) {
                uint8_t idx = ((const uint8_t *) tex->texels)[(tv << tex->log2_w) + tu];
                if (idx == 0 && (flags & VKVM_S3D_COLOR_KEY)) {
                    goto next;
                }
                c = tex->palette[idx];
            } else {
                c = ((const uint16_t *) tex->texels)[(tv << tex->log2_w) + tu];
            }
            if (flags & VKVM_S3D_MODULATE) {
                c = gouraud ? modulate(c, r >> 16, g >> 16, b >> 16)
                            : modulate(c, st->flat >> 11 << 3, (st->flat >> 5 & 63) << 2,
                                       (st->flat & 31) << 3);
            }
        } else if (gouraud) {
            c = VKVM_S3D_RGB565(r >> 16, g >> 16, b >> 16);
        } else {
            c = st->flat;
        }

        crow[x] = blend(crow[x], c, s->blend, s->alpha);
        if (depth_write) {
            zrow[x] = (uint16_t) zi;
        }
        drawn++;
next:
        z += dz;
        if (gouraud) { r += dr; g += dg; b += db; }
        if (tex) { u += du; v += dv; }
    }
    return drawn;
}

static long raster(const vkvm_s3d_target *t, const vkvm_s3d_state *s,
                   const svert *v0, const svert *v1, const svert *v2, uint16_t flat) {
    const svert *top = v0, *mid = v1, *bot = v2, *tmp;
    setup st;
    float area, inv_area;
    int y, y0, y1, ry0, ry1;
    long drawn = 0;

    area = (v1->sx - v0->sx) * (v2->sy - v0->sy) - (v2->sx - v0->sx) * (v1->sy - v0->sy);
    if (area == 0.0f || area != area) {
        return 0;
    }
    /* Screen y points down, so a counter-clockwise (front) NDC triangle has area < 0. */
    if (s->cull == VKVM_S3D_CULL_BACK && area > 0.0f) return 0;
    if (s->cull == VKVM_S3D_CULL_FRONT && area < 0.0f) return 0;

    inv_area = 1.0f / area;
    memset(&st, 0, sizeof st);
    st.t = t;
    st.s = s;
    st.flat = flat;
    st.ox = v0->sx;
    st.oy = v0->sy;
    make_grad(&st.z, v0->sz, v1->sz, v2->sz, v0, v1, v2, inv_area);
    make_grad(&st.r, v0->r, v1->r, v2->r, v0, v1, v2, inv_area);
    make_grad(&st.g, v0->g, v1->g, v2->g, v0, v1, v2, inv_area);
    make_grad(&st.b, v0->b, v1->b, v2->b, v0, v1, v2, inv_area);
    if (s->texture) {
        make_grad(&st.q,  v0->q,  v1->q,  v2->q,  v0, v1, v2, inv_area);
        make_grad(&st.uq, v0->uq, v1->uq, v2->uq, v0, v1, v2, inv_area);
        make_grad(&st.vq, v0->vq, v1->vq, v2->vq, v0, v1, v2, inv_area);
        make_grad(&st.u,  v0->u,  v1->u,  v2->u,  v0, v1, v2, inv_area);
        make_grad(&st.v,  v0->v,  v1->v,  v2->v,  v0, v1, v2, inv_area);
    }

    /* Sort by y: top <= mid <= bot. */
    if (mid->sy < top->sy) { tmp = top; top = mid; mid = tmp; }
    if (bot->sy < mid->sy) { tmp = mid; mid = bot; bot = tmp; }
    if (mid->sy < top->sy) { tmp = top; top = mid; mid = tmp; }

    st.clip_x0 = s->vx > 0 ? s->vx : 0;
    st.clip_x1 = s->vx + s->vw < t->width ? s->vx + s->vw : t->width;
    ry0 = s->vy > 0 ? s->vy : 0;
    ry1 = s->vy + s->vh < t->height ? s->vy + s->vh : t->height;

    /* Rows whose centre lies in [top, bot): top edges in, bottom edges out. */
    if (!(top->sy < bot->sy)) {
        return 0;
    }
    y0 = (int) ceilf(top->sy - 0.5f);
    y1 = (int) ceilf(bot->sy - 0.5f);
    if (y0 < ry0) y0 = ry0;
    if (y1 > ry1) y1 = ry1;

    for (y = y0; y < y1; y++) {
        float yc = (float) y + 0.5f;
        float xa = edge_x(top, bot, yc);
        float xb = yc < mid->sy ? edge_x(top, mid, yc) : edge_x(mid, bot, yc);
        float l = xa < xb ? xa : xb, r = xa < xb ? xb : xa;
        float fx0, fx1;
        int x0, x1;
        /* Clamp in float first: an off-screen vertex can put l or r beyond int range. */
        fx0 = ceilf(l - 0.5f);
        fx1 = ceilf(r - 0.5f);
        if (fx0 < (float) st.clip_x0) fx0 = (float) st.clip_x0;
        if (fx1 > (float) st.clip_x1) fx1 = (float) st.clip_x1;
        x0 = (int) fx0;
        x1 = (int) fx1;
        if (x0 < x1) {
            drawn += draw_span(&st, y, x0, x1);
        }
    }
    return drawn;
}

/* ---- public ----------------------------------------------------------------------------- */

void vkvm_s3d_clear(const vkvm_s3d_target *t, uint16_t color, uint16_t depth) {
    int x, y;
    for (y = 0; y < t->height; y++) {
        if (t->color) {
            uint16_t *row = t->color + (long) y * t->stride;
            for (x = 0; x < t->width; x++) row[x] = color;
        }
        if (t->depth) {
            uint16_t *row = t->depth + (long) y * t->stride;
            for (x = 0; x < t->width; x++) row[x] = depth;
        }
    }
}

void vkvm_s3d_state_init(vkvm_s3d_state *s, const vkvm_s3d_target *t) {
    s->texture = NULL;
    s->flags = VKVM_S3D_DEPTH_TEST | VKVM_S3D_DEPTH_WRITE | VKVM_S3D_GOURAUD
             | VKVM_S3D_PERSPECTIVE;
    s->cull = VKVM_S3D_CULL_BACK;
    s->blend = VKVM_S3D_BLEND_REPLACE;
    s->alpha = 255;
    s->vx = 0;
    s->vy = 0;
    s->vw = t->width;
    s->vh = t->height;
}

static void to_cvert(cvert *o, const vkvm_s3d_vertex *v) {
    o->x = v->x; o->y = v->y; o->z = v->z; o->w = v->w;
    o->u = v->u; o->v = v->v;
    o->r = v->r; o->g = v->g; o->b = v->b;
}

long vkvm_s3d_triangle(const vkvm_s3d_target *t, const vkvm_s3d_state *s,
                       const vkvm_s3d_vertex *a, const vkvm_s3d_vertex *b,
                       const vkvm_s3d_vertex *c) {
    cvert buf0[MAX_POLY], buf1[MAX_POLY];
    svert sv[MAX_POLY];
    int n, i, plane;
    long drawn = 0;
    uint16_t flat;

    if (!t->color || s->vw <= 0 || s->vh <= 0) {
        return 0;
    }
    if (s->texture && (s->texture->log2_w > 15 || s->texture->log2_h > 15)) {
        return 0;
    }

    to_cvert(&buf0[0], a);
    to_cvert(&buf0[1], b);
    to_cvert(&buf0[2], c);
    n = 3;
    for (plane = 0; plane < 3 && n >= 3; plane++) {
        cvert *in = (plane & 1) ? buf1 : buf0;
        cvert *out = (plane & 1) ? buf0 : buf1;
        n = clip_plane(out, in, n, plane);
    }
    if (n < 3) {
        return 0;
    }
    /* Three planes: the result ended in buf1. */
    for (i = 0; i < n; i++) {
        const cvert *cv = &buf1[i];
        float q = 1.0f / cv->w;
        svert *o = &sv[i];
        o->sx = (float) s->vx + (cv->x * q * 0.5f + 0.5f) * (float) s->vw;
        o->sy = (float) s->vy + (0.5f - cv->y * q * 0.5f) * (float) s->vh;
        o->sz = cv->z * q * 0.5f + 0.5f;
        o->q = q;
        o->uq = cv->u * q;
        o->vq = cv->v * q;
        o->u = cv->u;
        o->v = cv->v;
        o->r = cv->r;
        o->g = cv->g;
        o->b = cv->b;
    }

    /* A flat triangle takes vertex a's colour, whatever clipping did to the vertices. */
    flat = VKVM_S3D_RGB565(a->r, a->g, a->b);
    for (i = 1; i + 1 < n; i++) {
        drawn += raster(t, s, &sv[0], &sv[i], &sv[i + 1], flat);
    }
    return drawn;
}

/* ---- matrices --------------------------------------------------------------------------- */

void vkvm_s3d_identity(vkvm_s3d_mat4 *m) {
    int i;
    for (i = 0; i < 16; i++) m->m[i] = (i % 5 == 0) ? 1.0f : 0.0f;
}

void vkvm_s3d_mul(vkvm_s3d_mat4 *out, const vkvm_s3d_mat4 *a, const vkvm_s3d_mat4 *b) {
    vkvm_s3d_mat4 r;
    int i, j, k;
    for (i = 0; i < 4; i++) {
        for (j = 0; j < 4; j++) {
            float sum = 0.0f;
            for (k = 0; k < 4; k++) sum += a->m[i * 4 + k] * b->m[k * 4 + j];
            r.m[i * 4 + j] = sum;
        }
    }
    *out = r;
}

void vkvm_s3d_translate(vkvm_s3d_mat4 *m, float x, float y, float z) {
    vkvm_s3d_identity(m);
    m->m[3] = x;
    m->m[7] = y;
    m->m[11] = z;
}

void vkvm_s3d_scale(vkvm_s3d_mat4 *m, float x, float y, float z) {
    vkvm_s3d_identity(m);
    m->m[0] = x;
    m->m[5] = y;
    m->m[10] = z;
}

void vkvm_s3d_rotate(vkvm_s3d_mat4 *m, float radians, float x, float y, float z) {
    float c = cosf(radians), s = sinf(radians), k = 1.0f - c;
    vkvm_s3d_identity(m);
    m->m[0] = x * x * k + c;     m->m[1] = x * y * k - z * s; m->m[2]  = x * z * k + y * s;
    m->m[4] = y * x * k + z * s; m->m[5] = y * y * k + c;     m->m[6]  = y * z * k - x * s;
    m->m[8] = z * x * k - y * s; m->m[9] = z * y * k + x * s; m->m[10] = z * z * k + c;
}

void vkvm_s3d_perspective(vkvm_s3d_mat4 *m, float fovy, float aspect, float near, float far) {
    float f = 1.0f / tanf(fovy * 0.5f);
    int i;
    for (i = 0; i < 16; i++) m->m[i] = 0.0f;
    m->m[0] = f / aspect;
    m->m[5] = f;
    m->m[10] = (far + near) / (near - far);
    m->m[11] = 2.0f * far * near / (near - far);
    m->m[14] = -1.0f;
}

void vkvm_s3d_ortho(vkvm_s3d_mat4 *m, float l, float r, float b, float t, float n, float f) {
    vkvm_s3d_identity(m);
    m->m[0] = 2.0f / (r - l);
    m->m[3] = -(r + l) / (r - l);
    m->m[5] = 2.0f / (t - b);
    m->m[7] = -(t + b) / (t - b);
    m->m[10] = -2.0f / (f - n);
    m->m[11] = -(f + n) / (f - n);
}

void vkvm_s3d_transform(const vkvm_s3d_mat4 *m, float x, float y, float z,
                        vkvm_s3d_vertex *o) {
    o->x = m->m[0] * x + m->m[1] * y + m->m[2] * z + m->m[3];
    o->y = m->m[4] * x + m->m[5] * y + m->m[6] * z + m->m[7];
    o->z = m->m[8] * x + m->m[9] * y + m->m[10] * z + m->m[11];
    o->w = m->m[12] * x + m->m[13] * y + m->m[14] * z + m->m[15];
}
