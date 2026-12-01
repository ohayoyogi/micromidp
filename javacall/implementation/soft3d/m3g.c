/*
 * m3g: see vkvm_m3g.h. Loading; drawing is in m3g_render.c.
 */
#include "vkvm_m3g.h"
#include "vkvm_inflate.h"

#include <math.h>
#include <string.h>

/* ---- arena -------------------------------------------------------------------------------- */

static void *alloc(vkvm_m3d_arena *a, size_t n, int *err) {
    size_t at = (a->used + 7u) & ~(size_t) 7u;
    if (*err) return NULL;
    if (a->base == NULL || at + n > a->size) {
        *err = VKVM_M3D_ERR_NOMEM;
        return NULL;
    }
    a->used = at + n;
    memset(a->base + at, 0, n);
    return a->base + at;
}

/* ---- reader over one object's data -------------------------------------------------------- */

typedef struct {
    const uint8_t *p;
    size_t len, pos;
    int err;
} rd;

static int need(rd *r, size_t n) {
    if (r->err || r->len - r->pos < n) {
        r->err = VKVM_M3D_ERR_FORMAT;
        return 0;
    }
    return 1;
}

static uint32_t byte_(rd *r) {
    if (!need(r, 1)) return 0;
    return r->p[r->pos++];
}

static int boolean_(rd *r) {
    uint32_t b = byte_(r);
    if (b > 1) r->err = VKVM_M3D_ERR_FORMAT;
    return (int) b;
}

static uint32_t u16_(rd *r) {
    uint32_t v;
    if (!need(r, 2)) return 0;
    v = r->p[r->pos] | (uint32_t) r->p[r->pos + 1] << 8;
    r->pos += 2;
    return v;
}

static uint32_t u32_(rd *r) {
    uint32_t v;
    if (!need(r, 4)) return 0;
    v = r->p[r->pos] | (uint32_t) r->p[r->pos + 1] << 8 | (uint32_t) r->p[r->pos + 2] << 16
      | (uint32_t) r->p[r->pos + 3] << 24;
    r->pos += 4;
    return v;
}

/* Float32: little-endian IEEE-754; NaN and infinity are errors (format section 3.1). */
static float f32_(rd *r) {
    union { uint32_t u; float f; } c;
    c.u = u32_(r);
    if ((c.u & 0x7F800000u) == 0x7F800000u) r->err = VKVM_M3D_ERR_FORMAT;
    return c.f;
}

static void skip_(rd *r, size_t n) {
    if (need(r, n)) r->pos += n;
}

/* ---- objects ------------------------------------------------------------------------------ */

typedef struct {
    rd r;
    vkvm_m3g_file *f;
    vkvm_m3d_arena *a;
    uint32_t self;      /* this object's index */
    int err;
} ctx;

/* A reference: 0 (null) or an earlier object whose type is one of the allowed ones. */
static void *ref(ctx *c, const uint8_t *allowed, int nallowed, int *is_null) {
    uint32_t i = u32_(&c->r);
    int k;
    if (is_null) *is_null = i == 0;
    if (i == 0 || c->r.err) return NULL;
    if (i >= c->self) {
        c->r.err = VKVM_M3D_ERR_FORMAT;
        return NULL;
    }
    for (k = 0; k < nallowed; k++) {
        if (c->f->types[i] == allowed[k]) return c->f->objects[i];
    }
    c->r.err = VKVM_M3D_ERR_FORMAT;
    return NULL;
}

static const uint8_t NODE_TYPES[] = {
    M3G_CAMERA, M3G_GROUP, M3G_LIGHT, M3G_MESH, M3G_MORPHING_MESH, M3G_SKINNED_MESH,
    M3G_SPRITE3D, M3G_WORLD
};
#define REF1(c, t) ref((c), (const uint8_t[]) { (t) }, 1, NULL)

static void object3d(ctx *c) {
    uint32_t n, i;
    (void) u32_(&c->r);                     /* userID */
    n = u32_(&c->r);                        /* animation tracks */
    for (i = 0; i < n && !c->r.err; i++) (void) REF1(c, M3G_ANIMATION_TRACK);
    n = u32_(&c->r);                        /* user parameters */
    for (i = 0; i < n && !c->r.err; i++) {
        (void) u32_(&c->r);
        skip_(&c->r, u32_(&c->r));
    }
}

static void identity(vkvm_m3g_matrix *m) {
    memset(m, 0, sizeof *m);
    m->m[0] = m->m[5] = m->m[10] = m->m[15] = 1.0f;
}

static void mul(vkvm_m3g_matrix *out, const vkvm_m3g_matrix *a, const vkvm_m3g_matrix *b) {
    vkvm_m3g_matrix r;
    int i, j, k;
    for (i = 0; i < 4; i++) {
        for (j = 0; j < 4; j++) {
            float s = 0.0f;
            for (k = 0; k < 4; k++) s += a->m[i * 4 + k] * b->m[k * 4 + j];
            r.m[i * 4 + j] = s;
        }
    }
    *out = r;
}

/* Transformable: the composite T R S M (API Transformable.getCompositeTransform). */
static void transformable(ctx *c, vkvm_m3g_matrix *out) {
    vkvm_m3g_matrix t, rm, s, g;
    identity(&t); identity(&rm); identity(&s); identity(&g);
    object3d(c);
    if (boolean_(&c->r)) {
        float tx = f32_(&c->r), ty = f32_(&c->r), tz = f32_(&c->r);
        float sx = f32_(&c->r), sy = f32_(&c->r), sz = f32_(&c->r);
        float angle = f32_(&c->r), ax = f32_(&c->r), ay = f32_(&c->r), az = f32_(&c->r);
        float len = sqrtf(ax * ax + ay * ay + az * az);
        t.m[3] = tx; t.m[7] = ty; t.m[11] = tz;
        s.m[0] = sx; s.m[5] = sy; s.m[10] = sz;
        if (angle != 0.0f) {
            float rad = angle * 3.14159265f / 180.0f, co = cosf(rad), si = sinf(rad), k;
            if (len == 0.0f) {
                c->r.err = VKVM_M3D_ERR_FORMAT;
            } else {
                ax /= len; ay /= len; az /= len;
                k = 1.0f - co;
                rm.m[0] = ax * ax * k + co;      rm.m[1] = ax * ay * k - az * si;
                rm.m[2] = ax * az * k + ay * si; rm.m[4] = ay * ax * k + az * si;
                rm.m[5] = ay * ay * k + co;      rm.m[6] = ay * az * k - ax * si;
                rm.m[8] = az * ax * k - ay * si; rm.m[9] = az * ay * k + ax * si;
                rm.m[10] = az * az * k + co;
            }
        }
    }
    if (boolean_(&c->r)) {
        int i;
        for (i = 0; i < 16; i++) g.m[i] = f32_(&c->r);
    }
    mul(out, &t, &rm);
    mul(out, out, &s);
    mul(out, out, &g);
}

static vkvm_m3g_node *node(ctx *c, uint8_t type) {
    vkvm_m3g_node *n = (vkvm_m3g_node *) alloc(c->a, sizeof *n, &c->err);
    if (!n) return NULL;
    n->type = type;
    transformable(c, &n->local);
    n->rendering_enabled = boolean_(&c->r);
    (void) boolean_(&c->r);                 /* picking */
    n->alpha_factor = (float) byte_(&c->r) / 255.0f;
    n->scope = u32_(&c->r);
    if (boolean_(&c->r)) {                  /* alignment: read, not applied */
        (void) byte_(&c->r);
        (void) byte_(&c->r);
        (void) ref(c, NODE_TYPES, (int) sizeof NODE_TYPES, NULL);
        (void) ref(c, NODE_TYPES, (int) sizeof NODE_TYPES, NULL);
    }
    return n;
}

static void group(ctx *c, vkvm_m3g_node *n) {
    uint32_t i, k = 0;
    n->nchildren = u32_(&c->r);
    if (c->r.err || n->nchildren > (c->r.len - c->r.pos) / 4) {
        c->r.err = VKVM_M3D_ERR_FORMAT;
        return;
    }
    n->children = (const vkvm_m3g_node **) alloc(c->a, n->nchildren * sizeof(void *), &c->err);
    for (i = 0; i < n->nchildren && !c->r.err && !c->err; i++) {
        vkvm_m3g_node *ch = (vkvm_m3g_node *) ref(c, NODE_TYPES, (int) sizeof NODE_TYPES, NULL);
        if (ch) {
            /* A node has at most one parent (API Group.addChild). */
            if (ch->parent || ch->type == M3G_WORLD) {
                c->r.err = VKVM_M3D_ERR_FORMAT;
                return;
            }
            ch->parent = n;
            n->children[k++] = ch;
        }
    }
    n->nchildren = k;
}

static void mesh(ctx *c, vkvm_m3g_node *n) {
    uint32_t i;
    n->vertices = (const vkvm_m3g_vertices *) REF1(c, M3G_VERTEX_BUFFER);
    n->nsub = u32_(&c->r);
    if (c->r.err || n->nsub > (c->r.len - c->r.pos) / 8) {
        c->r.err = VKVM_M3D_ERR_FORMAT;
        return;
    }
    n->sub_strips = (const vkvm_m3g_strips **) alloc(c->a, n->nsub * sizeof(void *), &c->err);
    n->sub_appearance = (const vkvm_m3g_appearance **) alloc(c->a, n->nsub * sizeof(void *),
                                                            &c->err);
    for (i = 0; i < n->nsub && !c->r.err && !c->err; i++) {
        n->sub_strips[i] = (const vkvm_m3g_strips *) REF1(c, M3G_TRIANGLE_STRIP_ARRAY);
        n->sub_appearance[i] = (const vkvm_m3g_appearance *) REF1(c, M3G_APPEARANCE);
    }
}

/* Pixels of one entry of a format, in bytes. */
static int bpp(uint8_t format) {
    switch (format) {
    case M3G_IMAGE_ALPHA: case M3G_IMAGE_LUMINANCE: return 1;
    case M3G_IMAGE_LUMINANCE_ALPHA: return 2;
    case M3G_IMAGE_RGB: return 3;
    case M3G_IMAGE_RGBA: return 4;
    default: return 0;
    }
}

static uint16_t to565(uint8_t format, const uint8_t *e) {
    switch (format) {
    case M3G_IMAGE_ALPHA:           return 0xFFFF;  /* colour white, alpha not kept */
    case M3G_IMAGE_LUMINANCE:
    case M3G_IMAGE_LUMINANCE_ALPHA: return VKVM_S3D_RGB565(e[0], e[0], e[0]);
    default:                        return VKVM_S3D_RGB565(e[0], e[1], e[2]);
    }
}

static int pow2(uint32_t v) {
    return v != 0 && (v & (v - 1)) == 0;
}

static int log2u(uint32_t v) {
    int n = 0;
    while ((1u << n) < v) n++;
    return n;
}

static vkvm_m3g_image *image2d(ctx *c) {
    vkvm_m3g_image *im = (vkvm_m3g_image *) alloc(c->a, sizeof *im, &c->err);
    uint32_t npal, npix, i, w, h;
    int e;
    const uint8_t *pal, *pix;
    if (!im) return NULL;
    object3d(c);
    im->format = (uint8_t) byte_(&c->r);
    e = bpp(im->format);
    if (!e) c->r.err = VKVM_M3D_ERR_FORMAT;
    if (boolean_(&c->r)) {          /* mutable: no pixels in the file */
        im->width = (int) u32_(&c->r);
        im->height = (int) u32_(&c->r);
        return im;
    }
    w = u32_(&c->r);
    h = u32_(&c->r);
    im->width = (int) w;
    im->height = (int) h;
    npal = u32_(&c->r);
    if (!need(&c->r, npal)) return im;
    pal = c->r.p + c->r.pos;
    c->r.pos += npal;
    npix = u32_(&c->r);
    if (!need(&c->r, npix)) return im;
    pix = c->r.p + c->r.pos;
    c->r.pos += npix;
    if (w == 0 || h == 0 || w > 4096 || h > 4096
        || (npal ? (npal % (uint32_t) e != 0 || npal / e > 256 || npix != w * h)
                 : npix != w * h * (uint32_t) e)) {
        c->r.err = VKVM_M3D_ERR_FORMAT;
        return im;
    }
    /* soft3d wraps by masking, so only power-of-two images become textures (as the API
     * requires for Texture2D anyway). Width and height up to 2^15 fit its fields. */
    if (pow2(w) && pow2(h)) {
        uint16_t *t = (uint16_t *) alloc(c->a, (size_t) w * h * 2, &c->err);
        if (!t) return im;
        for (i = 0; i < w * h; i++) {
            if (npal) {
                uint32_t k = pix[i];
                t[i] = k * (uint32_t) e < npal ? to565(im->format, pal + k * e) : 0;
            } else {
                t[i] = to565(im->format, pix + i * e);
            }
        }
        im->tex.texels = t;
        im->tex.format = VKVM_S3D_TEX_RGB565;
        im->tex.log2_w = (uint8_t) log2u(w);
        im->tex.log2_h = (uint8_t) log2u(h);
    }
    return im;
}

static vkvm_m3g_array *vertex_array(ctx *c) {
    vkvm_m3g_array *va = (vkvm_m3g_array *) alloc(c->a, sizeof *va, &c->err);
    uint32_t enc, i, k;
    if (!va) return NULL;
    object3d(c);
    va->size = (uint8_t) byte_(&c->r);
    va->components = (uint8_t) byte_(&c->r);
    enc = byte_(&c->r);
    va->count = (uint16_t) u16_(&c->r);
    if (c->r.err || (va->size != 1 && va->size != 2) || va->components < 2
        || va->components > 4 || enc > 1
        || (size_t) va->count * va->components * va->size > c->r.len - c->r.pos) {
        c->r.err = VKVM_M3D_ERR_FORMAT;
        return va;
    }
    va->data = (int16_t *) alloc(c->a, (size_t) va->count * va->components * 2, &c->err);
    if (!va->data) return va;
    {
        /* Vertex by vertex; with delta encoding, one accumulator per component that wraps
         * at the component's own width (format section 11.28). */
        int32_t acc[4] = { 0, 0, 0, 0 };
        for (i = 0; i < va->count; i++) {
            for (k = 0; k < va->components; k++) {
                int32_t v = va->size == 1 ? (int32_t) byte_(&c->r) : (int32_t) u16_(&c->r);
                acc[k] = enc ? acc[k] + v : v;
                /* bytes are signed in the API (VertexArray.set(int, int, byte[])) */
                va->data[i * va->components + k] = va->size == 1 ? (int16_t) (int8_t) acc[k]
                                                                  : (int16_t) acc[k];
            }
        }
    }
    return va;
}

static vkvm_m3g_vertices *vertex_buffer(ctx *c) {
    vkvm_m3g_vertices *vb = (vkvm_m3g_vertices *) alloc(c->a, sizeof *vb, &c->err);
    uint32_t n, i;
    if (!vb) return NULL;
    object3d(c);
    for (i = 0; i < 4; i++) vb->default_rgba[i] = (uint8_t) byte_(&c->r);
    vb->positions = (const vkvm_m3g_array *) REF1(c, M3G_VERTEX_ARRAY);
    for (i = 0; i < 3; i++) vb->pos_bias[i] = f32_(&c->r);
    vb->pos_scale = f32_(&c->r);
    vb->normals = (const vkvm_m3g_array *) REF1(c, M3G_VERTEX_ARRAY);
    vb->colors = (const vkvm_m3g_array *) REF1(c, M3G_VERTEX_ARRAY);
    n = u32_(&c->r);
    for (i = 0; i < n && !c->r.err; i++) {
        const vkvm_m3g_array *tc = (const vkvm_m3g_array *) REF1(c, M3G_VERTEX_ARRAY);
        float b0 = f32_(&c->r), b1 = f32_(&c->r), b2 = f32_(&c->r), s = f32_(&c->r);
        if (i == 0) {       /* texture unit 0 only */
            vb->texcoords = tc;
            vb->tex_bias[0] = b0; vb->tex_bias[1] = b1; vb->tex_bias[2] = b2;
            vb->tex_scale = s;
        }
    }
    return vb;
}

static vkvm_m3g_strips *strip_array(ctx *c) {
    vkvm_m3g_strips *s = (vkvm_m3g_strips *) alloc(c->a, sizeof *s, &c->err);
    uint32_t enc, start = 0, n = 0, i, total = 0;
    size_t idx_at = 0;
    if (!s) return NULL;
    object3d(c);
    enc = byte_(&c->r);
    switch (enc) {
    case 0: start = u32_(&c->r); break;
    case 1: start = byte_(&c->r); break;
    case 2: start = u16_(&c->r); break;
    case 128: case 129: case 130:
        n = u32_(&c->r);
        idx_at = c->r.pos;
        skip_(&c->r, (size_t) n * (enc == 128 ? 4 : enc == 129 ? 1 : 2));
        break;
    default: c->r.err = VKVM_M3D_ERR_FORMAT; return s;
    }
    s->nstrips = u32_(&c->r);
    if (c->r.err || s->nstrips > (c->r.len - c->r.pos) / 4) {
        c->r.err = VKVM_M3D_ERR_FORMAT;
        return s;
    }
    s->strips = (uint32_t *) alloc(c->a, s->nstrips * 4, &c->err);
    for (i = 0; i < s->nstrips && !c->err; i++) {
        s->strips[i] = u32_(&c->r);
        if (s->strips[i] < 3 || s->strips[i] > 65535) c->r.err = VKVM_M3D_ERR_FORMAT;
        total += s->strips[i];
        if (total > 1u << 22) c->r.err = VKVM_M3D_ERR_FORMAT;
    }
    if (c->r.err || c->err) return s;
    if (enc & 128) {
        if (n != total) { c->r.err = VKVM_M3D_ERR_FORMAT; return s; }
    } else if ((uint64_t) start + total > 65536) {
        c->r.err = VKVM_M3D_ERR_FORMAT;
        return s;
    }
    s->count = total;
    s->indices = (uint32_t *) alloc(c->a, (size_t) total * 4, &c->err);
    if (!s->indices) return s;
    for (i = 0; i < total; i++) {
        const uint8_t *p = c->r.p + idx_at;
        s->indices[i] = enc == 128 ? (p[i * 4] | (uint32_t) p[i * 4 + 1] << 8
                                      | (uint32_t) p[i * 4 + 2] << 16 | (uint32_t) p[i * 4 + 3] << 24)
                      : enc == 129 ? p[i]
                      : enc == 130 ? (p[i * 2] | (uint32_t) p[i * 2 + 1] << 8)
                      : start + i;
    }
    return s;
}

static int parse_object(vkvm_m3g_file *f, uint32_t index, uint8_t type, const uint8_t *data,
                        size_t len, vkvm_m3d_arena *a) {
    ctx c;
    void *obj = NULL;
    uint32_t i;
    memset(&c, 0, sizeof c);
    c.r.p = data;
    c.r.len = len;
    c.f = f;
    c.a = a;
    c.self = index;
    switch (type) {
    case M3G_APPEARANCE: {
        vkvm_m3g_appearance *ap = (vkvm_m3g_appearance *) alloc(a, sizeof *ap, &c.err);
        uint32_t n;
        if (!ap) break;
        object3d(&c);
        ap->layer = (int) (int8_t) byte_(&c.r);
        ap->compositing = (const vkvm_m3g_compositing *) REF1(&c, M3G_COMPOSITING_MODE);
        (void) REF1(&c, M3G_FOG);
        ap->polygon_mode = (const vkvm_m3g_polygon_mode *) REF1(&c, M3G_POLYGON_MODE);
        ap->material = (const vkvm_m3g_material *) REF1(&c, M3G_MATERIAL);
        n = u32_(&c.r);
        for (i = 0; i < n && !c.r.err; i++) {
            const vkvm_m3g_texture *t = (const vkvm_m3g_texture *) REF1(&c, M3G_TEXTURE2D);
            if (i == 0) ap->texture = t;
        }
        obj = ap;
        break;
    }
    case M3G_BACKGROUND: {
        vkvm_m3g_background *bg = (vkvm_m3g_background *) alloc(a, sizeof *bg, &c.err);
        if (!bg) break;
        object3d(&c);
        for (i = 0; i < 4; i++) bg->color[i] = (uint8_t) byte_(&c.r);
        (void) REF1(&c, M3G_IMAGE2D);
        skip_(&c.r, 2 + 16);
        bg->depth_clear = boolean_(&c.r);
        bg->color_clear = boolean_(&c.r);
        obj = bg;
        break;
    }
    case M3G_CAMERA: {
        vkvm_m3g_node *n = node(&c, type);
        if (!n) break;
        n->projection = (uint8_t) byte_(&c.r);
        if (n->projection == M3G_CAMERA_GENERIC) {
            for (i = 0; i < 16; i++) n->proj.m[i] = f32_(&c.r);
        } else if (n->projection == M3G_CAMERA_PARALLEL
                   || n->projection == M3G_CAMERA_PERSPECTIVE) {
            n->fovy = f32_(&c.r);
            n->aspect = f32_(&c.r);
            n->znear = f32_(&c.r);
            n->zfar = f32_(&c.r);
        } else {
            c.r.err = VKVM_M3D_ERR_FORMAT;
        }
        obj = n;
        break;
    }
    case M3G_COMPOSITING_MODE: {
        vkvm_m3g_compositing *cm = (vkvm_m3g_compositing *) alloc(a, sizeof *cm, &c.err);
        if (!cm) break;
        object3d(&c);
        cm->depth_test = boolean_(&c.r);
        cm->depth_write = boolean_(&c.r);
        cm->color_write = boolean_(&c.r);
        (void) boolean_(&c.r);              /* alpha write */
        cm->blending = (uint8_t) byte_(&c.r);
        cm->alpha_threshold = (uint8_t) byte_(&c.r);
        (void) f32_(&c.r);
        (void) f32_(&c.r);
        if (cm->blending < M3G_BLEND_ALPHA || cm->blending > M3G_BLEND_REPLACE) {
            c.r.err = VKVM_M3D_ERR_FORMAT;
        }
        obj = cm;
        break;
    }
    case M3G_POLYGON_MODE: {
        vkvm_m3g_polygon_mode *pm = (vkvm_m3g_polygon_mode *) alloc(a, sizeof *pm, &c.err);
        if (!pm) break;
        object3d(&c);
        pm->culling = (uint8_t) byte_(&c.r);
        pm->shading = (uint8_t) byte_(&c.r);
        pm->winding = (uint8_t) byte_(&c.r);
        pm->two_sided_lighting = boolean_(&c.r);
        (void) boolean_(&c.r);
        (void) boolean_(&c.r);
        if (pm->culling < M3G_CULL_BACK || pm->culling > M3G_CULL_NONE
            || (pm->shading != M3G_SHADE_FLAT && pm->shading != M3G_SHADE_SMOOTH)
            || (pm->winding != M3G_WINDING_CCW && pm->winding != M3G_WINDING_CW)) {
            c.r.err = VKVM_M3D_ERR_FORMAT;
        }
        obj = pm;
        break;
    }
    case M3G_GROUP:
    case M3G_WORLD: {
        vkvm_m3g_node *n = node(&c, type);
        if (!n) break;
        group(&c, n);
        if (type == M3G_WORLD) {
            n->active_camera = (const vkvm_m3g_node *) REF1(&c, M3G_CAMERA);
            n->background = (const vkvm_m3g_background *) REF1(&c, M3G_BACKGROUND);
        }
        obj = n;
        break;
    }
    case M3G_IMAGE2D:
        obj = image2d(&c);
        break;
    case M3G_TRIANGLE_STRIP_ARRAY:
        obj = strip_array(&c);
        break;
    case M3G_LIGHT: {
        vkvm_m3g_node *n = node(&c, type);
        if (!n) break;
        n->att_constant = f32_(&c.r);
        n->att_linear = f32_(&c.r);
        n->att_quadratic = f32_(&c.r);
        for (i = 0; i < 3; i++) n->light_color[i] = (uint8_t) byte_(&c.r);
        n->light_mode = (uint8_t) byte_(&c.r);
        n->intensity = f32_(&c.r);
        n->spot_angle = f32_(&c.r);
        n->spot_exponent = f32_(&c.r);
        if (n->light_mode < M3G_LIGHT_AMBIENT || n->light_mode > M3G_LIGHT_SPOT
            || n->att_constant < 0 || n->att_linear < 0 || n->att_quadratic < 0) {
            c.r.err = VKVM_M3D_ERR_FORMAT;
        }
        obj = n;
        break;
    }
    case M3G_MATERIAL: {
        vkvm_m3g_material *m = (vkvm_m3g_material *) alloc(a, sizeof *m, &c.err);
        if (!m) break;
        object3d(&c);
        for (i = 0; i < 3; i++) m->ambient[i] = (uint8_t) byte_(&c.r);
        for (i = 0; i < 4; i++) m->diffuse[i] = (uint8_t) byte_(&c.r);
        for (i = 0; i < 3; i++) m->emissive[i] = (uint8_t) byte_(&c.r);
        for (i = 0; i < 3; i++) m->specular[i] = (uint8_t) byte_(&c.r);
        m->shininess = f32_(&c.r);
        m->vertex_color_tracking = boolean_(&c.r);
        obj = m;
        break;
    }
    case M3G_MESH:
    case M3G_MORPHING_MESH:
    case M3G_SKINNED_MESH: {
        vkvm_m3g_node *n = node(&c, type);
        if (!n) break;
        mesh(&c, n);
        /* Morph targets and skinning are read past, not applied: the base mesh is drawn. */
        if (type == M3G_MORPHING_MESH) {
            uint32_t k = u32_(&c.r);
            for (i = 0; i < k && !c.r.err; i++) {
                (void) REF1(&c, M3G_VERTEX_BUFFER);
                (void) f32_(&c.r);
            }
        } else if (type == M3G_SKINNED_MESH) {
            uint32_t k;
            (void) REF1(&c, M3G_GROUP);
            k = u32_(&c.r);
            for (i = 0; i < k && !c.r.err; i++) {
                (void) ref(&c, NODE_TYPES, (int) sizeof NODE_TYPES, NULL);
                skip_(&c.r, 12);
            }
        }
        obj = n;
        break;
    }
    case M3G_TEXTURE2D: {
        vkvm_m3g_texture *t = (vkvm_m3g_texture *) alloc(a, sizeof *t, &c.err);
        if (!t) break;
        transformable(&c, &t->transform);
        t->image = (const vkvm_m3g_image *) REF1(&c, M3G_IMAGE2D);
        for (i = 0; i < 3; i++) t->blend_color[i] = (uint8_t) byte_(&c.r);
        t->blending = (uint8_t) byte_(&c.r);
        t->wrap_s = (uint8_t) byte_(&c.r);
        t->wrap_t = (uint8_t) byte_(&c.r);
        (void) byte_(&c.r);
        (void) byte_(&c.r);
        if (!t->image || t->blending < M3G_FUNC_ADD || t->blending > M3G_FUNC_REPLACE
            || t->wrap_s < M3G_WRAP_CLAMP || t->wrap_s > M3G_WRAP_REPEAT
            || t->wrap_t < M3G_WRAP_CLAMP || t->wrap_t > M3G_WRAP_REPEAT) {
            c.r.err = VKVM_M3D_ERR_FORMAT;
        }
        obj = t;
        break;
    }
    case M3G_SPRITE3D: {
        vkvm_m3g_node *n = node(&c, type);    /* kept as a node; not drawn */
        if (!n) break;
        (void) REF1(&c, M3G_IMAGE2D);
        (void) REF1(&c, M3G_APPEARANCE);
        skip_(&c.r, 1 + 16);
        obj = n;
        break;
    }
    case M3G_VERTEX_ARRAY:
        obj = vertex_array(&c);
        break;
    case M3G_VERTEX_BUFFER:
        obj = vertex_buffer(&c);
        break;
    case M3G_ANIMATION_CONTROLLER:
    case M3G_ANIMATION_TRACK:
    case M3G_FOG:
    case M3G_KEYFRAME_SEQUENCE:
        /* Animation and fog are not applied; the objects are only indexed. */
        c.r.pos = c.r.len;
        break;
    case M3G_EXTERNAL:
        return VKVM_M3D_ERR_UNSUPPORTED;
    default:
        return VKVM_M3D_ERR_FORMAT;
    }
    if (c.err) return c.err;
    if (c.r.err) return c.r.err;
    if (c.r.pos != c.r.len) return VKVM_M3D_ERR_FORMAT;   /* extra data is disallowed */
    f->types[index] = type;
    f->objects[index] = obj;
    return VKVM_M3D_OK;
}

static const uint8_t IDENT[12] = {
    0xAB, 0x4A, 0x53, 0x52, 0x31, 0x38, 0x34, 0xBB, 0x0D, 0x0A, 0x1A, 0x0A
};

/* Walks the objects of one section; with f->types NULL it only counts them. */
static int section_objects(vkvm_m3g_file *f, const uint8_t *p, size_t n, uint32_t *index,
                           vkvm_m3d_arena *a, int first, size_t file_len) {
    size_t pos = 0;
    while (pos < n) {
        uint8_t type;
        uint32_t len;
        int e;
        if (n - pos < 5) return VKVM_M3D_ERR_FORMAT;
        type = p[pos];
        len = p[pos + 1] | (uint32_t) p[pos + 2] << 8 | (uint32_t) p[pos + 3] << 16
            | (uint32_t) p[pos + 4] << 24;
        pos += 5;
        if (len > n - pos) return VKVM_M3D_ERR_FORMAT;
        /* Section 0 holds exactly the header; the header appears nowhere else. */
        if ((type == M3G_HEADER) != (first != 0)) return VKVM_M3D_ERR_FORMAT;
        if (type == M3G_HEADER) {
            /* TotalFileSize catches a file cut at a section boundary */
            if (len < 11 || p[pos] != 1 || p[pos + 1] != 0) return VKVM_M3D_ERR_VERSION;
            if (p[pos + 2]) return VKVM_M3D_ERR_UNSUPPORTED;        /* external references */
            if ((p[pos + 3] | (uint32_t) p[pos + 4] << 8 | (uint32_t) p[pos + 5] << 16
                 | (uint32_t) p[pos + 6] << 24) != file_len) {
                return VKVM_M3D_ERR_TRUNCATED;
            }
        }
        if (f->types) {
            if (type == M3G_HEADER) {
                f->types[*index] = M3G_HEADER;
            } else {
                e = parse_object(f, *index, type, p + pos, len, a);
                if (e) return e;
            }
        }
        (*index)++;
        pos += len;
        if (first) break;
    }
    return pos == n ? VKVM_M3D_OK : VKVM_M3D_ERR_FORMAT;
}

/* Two passes over the sections: count the objects, then load them. */
static int sections(vkvm_m3g_file *f, const uint8_t *data, size_t len, vkvm_m3d_arena *a) {
    size_t pos = 12;
    uint32_t index = 1;
    int first = 1, e = 0;
    while (pos < len) {
        uint32_t total, ulen, sum;
        const uint8_t *objs;
        uint8_t scheme;
        if (len - pos < 13) return VKVM_M3D_ERR_TRUNCATED;
        scheme = data[pos];
        total = data[pos + 1] | (uint32_t) data[pos + 2] << 8 | (uint32_t) data[pos + 3] << 16
              | (uint32_t) data[pos + 4] << 24;
        ulen = data[pos + 5] | (uint32_t) data[pos + 6] << 8 | (uint32_t) data[pos + 7] << 16
             | (uint32_t) data[pos + 8] << 24;
        if (total < 13 || total > len - pos || scheme > 1 || (first && scheme != 0)) {
            return VKVM_M3D_ERR_FORMAT;
        }
        sum = data[pos + total - 4] | (uint32_t) data[pos + total - 3] << 8
            | (uint32_t) data[pos + total - 2] << 16 | (uint32_t) data[pos + total - 1] << 24;
        if (vkvm_adler32(1, data + pos, total - 4) != sum) return VKVM_M3D_ERR_FORMAT;
        if (scheme == 0) {
            if (ulen != total - 13) return VKVM_M3D_ERR_FORMAT;
            objs = data + pos + 9;
        } else {
            uint8_t *buf;
            if (ulen > 64u << 20) return VKVM_M3D_ERR_UNSUPPORTED;
            buf = (uint8_t *) alloc(a, ulen ? ulen : 1, &e);
            if (!buf) return e;
            if (vkvm_zlib_inflate(buf, ulen, data + pos + 9, total - 13) < 0) {
                return VKVM_M3D_ERR_FORMAT;
            }
            objs = buf;
        }
        e = section_objects(f, objs, ulen, &index, a, first, len);
        if (e) return e;
        first = 0;
        pos += total;
    }
    if (f->types == NULL) f->count = index;
    return first ? VKVM_M3D_ERR_FORMAT : VKVM_M3D_OK;
}

int vkvm_m3g_load(vkvm_m3g_file *f, const uint8_t *data, size_t len, vkvm_m3d_arena *a) {
    int e = 0;
    size_t mark = a->used;
    vkvm_m3d_arena scratch;
    memset(f, 0, sizeof *f);
    if (len < 12 || memcmp(data, IDENT, 12) != 0) return VKVM_M3D_ERR_FORMAT;
    /* Pass 1 counts objects; compressed sections are inflated twice, into scratch space
     * taken from the end of the arena and given back. */
    scratch = *a;
    e = sections(f, data, len, &scratch);
    if (e) return e;
    if (f->count < 2) return VKVM_M3D_ERR_FORMAT;
    f->types = (uint8_t *) alloc(a, f->count, &e);
    if (!e) f->objects = (void **) alloc(a, f->count * sizeof(void *), &e);
    if (!e) e = sections(f, data, len, a);
    if (e) {
        a->used = mark;
        memset(f, 0, sizeof *f);
    }
    return e;
}

const vkvm_m3g_node *vkvm_m3g_find_world(const vkvm_m3g_file *f) {
    uint32_t i;
    for (i = f->count; i-- > 1;) {
        if (f->types[i] == M3G_WORLD) return (const vkvm_m3g_node *) f->objects[i];
    }
    return NULL;
}

void vkvm_m3g_world_matrix(const vkvm_m3g_node *n, vkvm_m3g_matrix *out) {
    identity(out);
    for (; n; n = n->parent) mul(out, &n->local, out);
}
