/*
 * m3g: drawing a loaded World through soft3d. See vkvm_m3g.h.
 *
 * Follows the API's rendering model for what it implements:
 *   - the active camera's world transform is inverted for the view; its projection is
 *     PERSPECTIVE (fovy in degrees), PARALLEL (fovy is the view's height) or GENERIC;
 *   - per-vertex lighting from AMBIENT, DIRECTIONAL (shining along the light node's -Z),
 *     OMNI and SPOT lights in world space, with Material colours, vertex colour tracking
 *     and attenuation; without a Material, vertex colours or the default colour;
 *   - submeshes drawn in ascending Appearance layer, opaque before blended in each layer;
 *   - PolygonMode culling, winding and flat/smooth shading; CompositingMode depth test,
 *     depth write and blending (ALPHA and ALPHA_ADD; MODULATE and MODULATE_X2 are drawn
 *     as REPLACE); Texture2D unit 0 with its transform, wrapping and REPLACE vs the other
 *     functions (all drawn as MODULATE).
 * Not drawn: fog, sprites, morph targets, skinning, texture alpha, alpha test.
 */
#include "vkvm_m3g.h"

#include <math.h>
#include <string.h>

#define MAX_LIGHTS 8

typedef struct {
    uint8_t mode;
    float   rgb[3];             /* colour * intensity */
    float   pos[3], dir[3];     /* world position; direction the light shines along */
    float   kc, kl, kq;
    float   cos_cutoff, exponent;
} light;

typedef struct {
    const vkvm_s3d_target *t;
    const vkvm_s3d_state  *s;
    vkvm_m3g_matrix vp;         /* projection * view */
    float   eye[3];
    light   lights[MAX_LIGHTS];
    int     nlights;
    int     layer, blended;     /* the pass being drawn */
    int     min_layer, max_layer;
    long    drawn;
} renderer;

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

/* General 4x4 inverse by cofactors. Returns 0 if singular. */
static int invert(vkvm_m3g_matrix *out, const vkvm_m3g_matrix *in) {
    const float *m = in->m;
    float inv[16], det;
    int i;
    inv[0] = m[5] * m[10] * m[15] - m[5] * m[11] * m[14] - m[9] * m[6] * m[15]
           + m[9] * m[7] * m[14] + m[13] * m[6] * m[11] - m[13] * m[7] * m[10];
    inv[4] = -m[4] * m[10] * m[15] + m[4] * m[11] * m[14] + m[8] * m[6] * m[15]
           - m[8] * m[7] * m[14] - m[12] * m[6] * m[11] + m[12] * m[7] * m[10];
    inv[8] = m[4] * m[9] * m[15] - m[4] * m[11] * m[13] - m[8] * m[5] * m[15]
           + m[8] * m[7] * m[13] + m[12] * m[5] * m[11] - m[12] * m[7] * m[9];
    inv[12] = -m[4] * m[9] * m[14] + m[4] * m[10] * m[13] + m[8] * m[5] * m[14]
            - m[8] * m[6] * m[13] - m[12] * m[5] * m[10] + m[12] * m[6] * m[9];
    inv[1] = -m[1] * m[10] * m[15] + m[1] * m[11] * m[14] + m[9] * m[2] * m[15]
           - m[9] * m[3] * m[14] - m[13] * m[2] * m[11] + m[13] * m[3] * m[10];
    inv[5] = m[0] * m[10] * m[15] - m[0] * m[11] * m[14] - m[8] * m[2] * m[15]
           + m[8] * m[3] * m[14] + m[12] * m[2] * m[11] - m[12] * m[3] * m[10];
    inv[9] = -m[0] * m[9] * m[15] + m[0] * m[11] * m[13] + m[8] * m[1] * m[15]
           - m[8] * m[3] * m[13] - m[12] * m[1] * m[11] + m[12] * m[3] * m[9];
    inv[13] = m[0] * m[9] * m[14] - m[0] * m[10] * m[13] - m[8] * m[1] * m[14]
            + m[8] * m[2] * m[13] + m[12] * m[1] * m[10] - m[12] * m[2] * m[9];
    inv[2] = m[1] * m[6] * m[15] - m[1] * m[7] * m[14] - m[5] * m[2] * m[15]
           + m[5] * m[3] * m[14] + m[13] * m[2] * m[7] - m[13] * m[3] * m[6];
    inv[6] = -m[0] * m[6] * m[15] + m[0] * m[7] * m[14] + m[4] * m[2] * m[15]
           - m[4] * m[3] * m[14] - m[12] * m[2] * m[7] + m[12] * m[3] * m[6];
    inv[10] = m[0] * m[5] * m[15] - m[0] * m[7] * m[13] - m[4] * m[1] * m[15]
            + m[4] * m[3] * m[13] + m[12] * m[1] * m[7] - m[12] * m[3] * m[5];
    inv[14] = -m[0] * m[5] * m[14] + m[0] * m[6] * m[13] + m[4] * m[1] * m[14]
            - m[4] * m[2] * m[13] - m[12] * m[1] * m[6] + m[12] * m[2] * m[5];
    inv[3] = -m[1] * m[6] * m[11] + m[1] * m[7] * m[10] + m[5] * m[2] * m[11]
           - m[5] * m[3] * m[10] - m[9] * m[2] * m[7] + m[9] * m[3] * m[6];
    inv[7] = m[0] * m[6] * m[11] - m[0] * m[7] * m[10] - m[4] * m[2] * m[11]
           + m[4] * m[3] * m[10] + m[8] * m[2] * m[7] - m[8] * m[3] * m[6];
    inv[11] = -m[0] * m[5] * m[11] + m[0] * m[7] * m[9] + m[4] * m[1] * m[11]
            - m[4] * m[3] * m[9] - m[8] * m[1] * m[7] + m[8] * m[3] * m[5];
    inv[15] = m[0] * m[5] * m[10] - m[0] * m[6] * m[9] - m[4] * m[1] * m[10]
            + m[4] * m[2] * m[9] + m[8] * m[1] * m[6] - m[8] * m[2] * m[5];
    det = m[0] * inv[0] + m[1] * inv[4] + m[2] * inv[8] + m[3] * inv[12];
    if (det == 0.0f) return 0;
    det = 1.0f / det;
    for (i = 0; i < 16; i++) out->m[i] = inv[i] * det;
    return 1;
}

static void xform_point(const vkvm_m3g_matrix *m, const float in[3], float out[3]) {
    float w = m->m[12] * in[0] + m->m[13] * in[1] + m->m[14] * in[2] + m->m[15];
    int i;
    for (i = 0; i < 3; i++) {
        out[i] = m->m[i * 4] * in[0] + m->m[i * 4 + 1] * in[1] + m->m[i * 4 + 2] * in[2]
               + m->m[i * 4 + 3];
    }
    if (w != 0.0f && w != 1.0f) {
        out[0] /= w; out[1] /= w; out[2] /= w;
    }
}

static void xform_dir(const vkvm_m3g_matrix *m, const float in[3], float out[3]) {
    int i;
    for (i = 0; i < 3; i++) {
        out[i] = m->m[i * 4] * in[0] + m->m[i * 4 + 1] * in[1] + m->m[i * 4 + 2] * in[2];
    }
}

static float dot3(const float *a, const float *b) {
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

static void norm3(float *v) {
    float l = sqrtf(dot3(v, v));
    if (l > 0.0f) { v[0] /= l; v[1] /= l; v[2] /= l; }
}

/* ---- lights ------------------------------------------------------------------------------- */

static void collect_lights(renderer *r, const vkvm_m3g_node *n) {
    uint32_t i;
    if (!n->rendering_enabled) return;
    if (n->type == M3G_LIGHT && r->nlights < MAX_LIGHTS) {
        light *l = &r->lights[r->nlights++];
        vkvm_m3g_matrix w;
        float o[3] = { 0, 0, 0 }, z[3] = { 0, 0, -1 };
        vkvm_m3g_world_matrix(n, &w);
        l->mode = n->light_mode;
        for (i = 0; i < 3; i++) l->rgb[i] = n->light_color[i] / 255.0f * n->intensity;
        xform_point(&w, o, l->pos);
        xform_dir(&w, z, l->dir);
        norm3(l->dir);
        l->kc = n->att_constant;
        l->kl = n->att_linear;
        l->kq = n->att_quadratic;
        l->cos_cutoff = cosf(n->spot_angle * 3.14159265f / 180.0f);
        l->exponent = n->spot_exponent;
    }
    for (i = 0; i < n->nchildren; i++) collect_lights(r, n->children[i]);
}

/* ---- one vertex --------------------------------------------------------------------------- */

static void fetch(const vkvm_m3g_array *a, uint32_t i, float out[4], float def) {
    int k;
    for (k = 0; k < 4; k++) out[k] = def;
    if (!a || i >= a->count) return;
    for (k = 0; k < a->components; k++) out[k] = a->data[i * a->components + k];
}

/* Colour arrays are unsigned bytes in 0..255 (the API's colour convention). */
static void fetch_color(const vkvm_m3g_vertices *vb, uint32_t i, float rgba[4]) {
    int k;
    if (vb->colors && i < vb->colors->count) {
        const vkvm_m3g_array *a = vb->colors;
        for (k = 0; k < 4; k++) {
            rgba[k] = k < a->components ? (float) (uint8_t) a->data[i * a->components + k] / 255.0f
                                        : 1.0f;
        }
    } else {
        for (k = 0; k < 4; k++) rgba[k] = vb->default_rgba[k] / 255.0f;
    }
}

static void lit_color(const renderer *r, const vkvm_m3g_material *m, const float P[3],
                      const float N[3], const float vcol[4], float out[4]) {
    float amb[3], dif[4], V[3];
    int i, k;
    for (k = 0; k < 3; k++) {
        amb[k] = m->vertex_color_tracking ? vcol[k] : m->ambient[k] / 255.0f;
        dif[k] = m->vertex_color_tracking ? vcol[k] : m->diffuse[k] / 255.0f;
        out[k] = m->emissive[k] / 255.0f;
        V[k] = r->eye[k] - P[k];
    }
    dif[3] = m->vertex_color_tracking ? vcol[3] : m->diffuse[3] / 255.0f;
    norm3(V);
    for (i = 0; i < r->nlights; i++) {
        const light *l = &r->lights[i];
        float L[3], att = 1.0f, nl, d;
        if (l->mode == M3G_LIGHT_AMBIENT) {
            for (k = 0; k < 3; k++) out[k] += amb[k] * l->rgb[k];
            continue;
        }
        if (l->mode == M3G_LIGHT_DIRECTIONAL) {
            for (k = 0; k < 3; k++) L[k] = -l->dir[k];
        } else {
            for (k = 0; k < 3; k++) L[k] = l->pos[k] - P[k];
            d = sqrtf(dot3(L, L));
            norm3(L);
            att = l->kc + l->kl * d + l->kq * d * d;
            att = att > 0.0f ? 1.0f / att : 1.0f;
            if (l->mode == M3G_LIGHT_SPOT) {
                float c = -dot3(L, l->dir);
                att *= c >= l->cos_cutoff ? powf(c > 0.0f ? c : 0.0f, l->exponent) : 0.0f;
            }
        }
        nl = dot3(N, L);
        if (nl <= 0.0f) continue;
        for (k = 0; k < 3; k++) out[k] += dif[k] * l->rgb[k] * nl * att;
        if (m->specular[0] | m->specular[1] | m->specular[2]) {
            float H[3] = { L[0] + V[0], L[1] + V[1], L[2] + V[2] }, s;
            norm3(H);
            s = dot3(N, H);
            s = s > 0.0f ? powf(s, m->shininess) : 0.0f;
            for (k = 0; k < 3; k++) out[k] += m->specular[k] / 255.0f * l->rgb[k] * s * att;
        }
    }
    out[3] = dif[3];
}

typedef struct {
    const vkvm_m3g_node       *mesh;
    const vkvm_m3g_appearance *ap;
    const vkvm_m3g_texture    *tex;
    vkvm_m3g_matrix world, pvm, texm;
    int lit;
    float alpha_factor;
} draw_ctx;

static void make_vertex(const renderer *r, const draw_ctx *d, uint32_t i, vkvm_s3d_vertex *v,
                        float *alpha) {
    const vkvm_m3g_vertices *vb = d->mesh->vertices;
    float p[4], pm[3], P[3], col[4], out[4];
    int k;
    fetch(vb->positions, i, p, 0.0f);
    for (k = 0; k < 3; k++) pm[k] = p[k] * vb->pos_scale + vb->pos_bias[k];
    {
        vkvm_s3d_mat4 m4;
        memcpy(m4.m, d->pvm.m, sizeof m4.m);
        vkvm_s3d_transform(&m4, pm[0], pm[1], pm[2], v);
    }
    fetch_color(vb, i, col);
    if (d->lit) {
        float n[4], N[3];
        fetch(vb->normals, i, n, 0.0f);
        xform_point(&d->world, pm, P);
        xform_dir(&d->world, n, N);
        norm3(N);
        lit_color(r, d->ap->material, P, N, col, out);
    } else {
        memcpy(out, col, sizeof out);
    }
    {
        uint8_t c8[3];
        for (k = 0; k < 3; k++) {
            float c = out[k] < 0.0f ? 0.0f : out[k] > 1.0f ? 1.0f : out[k];
            c8[k] = (uint8_t) (c * 255.0f + 0.5f);
        }
        v->r = c8[0];
        v->g = c8[1];
        v->b = c8[2];
    }
    *alpha = out[3] * d->alpha_factor;
    if (d->tex && d->tex->image->tex.texels && vb->texcoords) {
        float tc[4], s[3], q[3];
        fetch(vb->texcoords, i, tc, 0.0f);
        for (k = 0; k < 3; k++) s[k] = (k < vb->texcoords->components ? tc[k] : 0.0f)
                                     * vb->tex_scale + vb->tex_bias[k];
        xform_point(&d->texm, s, q);
        v->u = q[0] * (float) (1 << d->tex->image->tex.log2_w);
        v->v = q[1] * (float) (1 << d->tex->image->tex.log2_h);
    } else {
        v->u = v->v = 0.0f;
    }
}

static void draw_submesh(renderer *r, draw_ctx *d, const vkvm_m3g_strips *st) {
    const vkvm_m3g_appearance *ap = d->ap;
    const vkvm_m3g_polygon_mode *pm = ap ? ap->polygon_mode : NULL;
    const vkvm_m3g_compositing *cm = ap ? ap->compositing : NULL;
    vkvm_s3d_state s = *r->s;
    uint8_t culling = pm ? pm->culling : M3G_CULL_BACK;
    int cw = pm && pm->winding == M3G_WINDING_CW;
    int flat = pm && pm->shading == M3G_SHADE_FLAT;
    uint8_t blending = cm ? cm->blending : M3G_BLEND_REPLACE;
    uint32_t nv = d->mesh->vertices->positions ? d->mesh->vertices->positions->count : 0;
    uint32_t i, k, o = 0;

    if (cm && !cm->color_write) return;
    s.flags = VKVM_S3D_PERSPECTIVE | (flat ? 0 : VKVM_S3D_GOURAUD);
    if (!cm || cm->depth_test) s.flags |= VKVM_S3D_DEPTH_TEST;
    if (!cm || cm->depth_write) s.flags |= VKVM_S3D_DEPTH_WRITE;
    s.cull = culling == M3G_CULL_NONE ? VKVM_S3D_CULL_NONE
           : (culling == M3G_CULL_BACK) != cw ? VKVM_S3D_CULL_BACK : VKVM_S3D_CULL_FRONT;
    s.blend = blending == M3G_BLEND_ALPHA ? VKVM_S3D_BLEND_ALPHA
            : blending == M3G_BLEND_ALPHA_ADD ? VKVM_S3D_BLEND_ADD : VKVM_S3D_BLEND_REPLACE;
    s.texture = NULL;
    if (d->tex && d->tex->image->tex.texels && d->mesh->vertices->texcoords) {
        s.texture = &d->tex->image->tex;
        if (d->tex->blending != M3G_FUNC_REPLACE) s.flags |= VKVM_S3D_MODULATE;
        if (d->tex->wrap_s == M3G_WRAP_CLAMP || d->tex->wrap_t == M3G_WRAP_CLAMP) {
            s.flags |= VKVM_S3D_TEX_CLAMP;
        }
    }

    for (i = 0; i < st->nstrips; i++) {
        uint32_t len = st->strips[i];
        for (k = 0; k + 2 < len; k++) {
            uint32_t a = st->indices[o + k], b = st->indices[o + k + 1], c = st->indices[o + k + 2];
            vkvm_s3d_vertex va, vb, vc;
            float aa, ab, ac;
            if (a >= nv || b >= nv || c >= nv || a == b || b == c || a == c) continue;
            if (k & 1) { uint32_t tmp = a; a = b; b = tmp; }   /* keep one orientation */
            make_vertex(r, d, a, &va, &aa);
            make_vertex(r, d, b, &vb, &ab);
            make_vertex(r, d, c, &vc, &ac);
            if (flat) {         /* the last vertex provides the colour, as in OpenGL ES */
                va.r = vc.r; va.g = vc.g; va.b = vc.b;
            }
            if (s.blend == VKVM_S3D_BLEND_ALPHA) {
                float al = (aa + ab + ac) / 3.0f;
                s.alpha = (uint8_t) ((al < 0 ? 0 : al > 1 ? 1 : al) * 255.0f + 0.5f);
            }
            r->drawn += vkvm_s3d_triangle(r->t, &s, &va, &vb, &vc);
        }
        o += len;
    }
}

static int blended_of(const vkvm_m3g_appearance *ap) {
    return ap && ap->compositing && ap->compositing->blending != M3G_BLEND_REPLACE;
}

/* Walks the tree; in the scan pass (layer > 64) it only records the range of layers. */
static void walk(renderer *r, const vkvm_m3g_node *n, const vkvm_m3g_matrix *parent) {
    vkvm_m3g_matrix w;
    uint32_t i;
    if (!n->rendering_enabled) return;
    mul(&w, parent, &n->local);
    if ((n->type == M3G_MESH || n->type == M3G_MORPHING_MESH || n->type == M3G_SKINNED_MESH)
        && n->vertices && n->vertices->positions) {
        for (i = 0; i < n->nsub; i++) {
            const vkvm_m3g_appearance *ap = n->sub_appearance[i];
            int layer = ap ? ap->layer : 0;
            if (!ap || !n->sub_strips[i]) continue;     /* a null appearance is not drawn */
            if (r->layer > 64) {
                if (layer < r->min_layer) r->min_layer = layer;
                if (layer > r->max_layer) r->max_layer = layer;
                continue;
            }
            if (layer != r->layer || blended_of(ap) != r->blended) continue;
            {
                draw_ctx d;
                d.mesh = n;
                d.ap = ap;
                d.tex = ap->texture;
                d.world = w;
                mul(&d.pvm, &r->vp, &w);
                if (d.tex) d.texm = d.tex->transform; else identity(&d.texm);
                /* Lighting needs normals; without them the API's behaviour is undefined,
                 * and the vertex colours are used. */
                d.lit = ap->material != NULL && n->vertices->normals != NULL;
                d.alpha_factor = n->alpha_factor;
                draw_submesh(r, &d, n->sub_strips[i]);
            }
        }
    }
    for (i = 0; i < n->nchildren; i++) walk(r, n->children[i], &w);
}

long vkvm_m3g_render_world(const vkvm_s3d_target *t, const vkvm_s3d_state *s,
                           const vkvm_m3g_node *world) {
    renderer r;
    vkvm_m3g_matrix cam, view, proj, id;
    const vkvm_m3g_node *c = world ? world->active_camera : NULL;
    float o[3] = { 0, 0, 0 };
    if (!c) return -1;
    memset(&r, 0, sizeof r);
    r.t = t;
    r.s = s;

    vkvm_m3g_world_matrix(c, &cam);
    if (!invert(&view, &cam)) return -1;
    xform_point(&cam, o, r.eye);
    if (c->projection == M3G_CAMERA_GENERIC) {
        proj = c->proj;
    } else {
        vkvm_s3d_mat4 p;
        if (c->projection == M3G_CAMERA_PERSPECTIVE) {
            vkvm_s3d_perspective(&p, c->fovy * 3.14159265f / 180.0f, c->aspect, c->znear,
                                 c->zfar);
        } else {
            float h = c->fovy * 0.5f, w = h * c->aspect;
            vkvm_s3d_ortho(&p, -w, w, -h, h, c->znear, c->zfar);
        }
        memcpy(proj.m, p.m, sizeof proj.m);
    }
    mul(&r.vp, &proj, &view);

    /* Background: colour and depth clears, within the viewport. */
    {
        const vkvm_m3g_background *bg = world->background;
        uint16_t col = bg ? VKVM_S3D_RGB565(bg->color[0], bg->color[1], bg->color[2]) : 0;
        int doc = bg ? bg->color_clear : 1, dod = bg ? bg->depth_clear : 1, x, y;
        for (y = s->vy; y < s->vy + s->vh && y < t->height; y++) {
            for (x = s->vx; x < s->vx + s->vw && x < t->width; x++) {
                if (y < 0 || x < 0) continue;
                if (doc) t->color[y * t->stride + x] = col;
                if (dod && t->depth) t->depth[y * t->stride + x] = 0xFFFF;
            }
        }
    }

    collect_lights(&r, world);
    identity(&id);
    r.layer = 65;
    r.min_layer = 64;
    r.max_layer = -64;
    walk(&r, world, &id);
    for (r.layer = r.min_layer; r.layer <= r.max_layer; r.layer++) {
        for (r.blended = 0; r.blended < 2; r.blended++) walk(&r, world, &id);
    }
    return r.drawn;
}
