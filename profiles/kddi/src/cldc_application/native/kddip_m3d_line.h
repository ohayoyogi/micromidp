/*
 * KDDIP screen-space point and line expansion. Part of micromidp, GPL-2.0-only.
 */
#ifndef KDDIP_M3D_LINE_H
#define KDDIP_M3D_LINE_H

#include <math.h>
#include "vkvm_soft3d.h"

static vkvm_s3d_vertex kddip_line_mix(const vkvm_s3d_vertex *a,
                                      const vkvm_s3d_vertex *b, float t) {
    vkvm_s3d_vertex v;
#define LERP(field) (a->field + (b->field - a->field) * t)
    v.x = LERP(x); v.y = LERP(y); v.z = LERP(z); v.w = LERP(w);
    v.u = LERP(u); v.v = LERP(v);
    v.r = (uint8_t) LERP(r); v.g = (uint8_t) LERP(g); v.b = (uint8_t) LERP(b);
#undef LERP
    return v;
}

/* Clip before division. In the native perspective projection, the near plane
 * already ensures w > 0; in parallel projection w is always 1. */
static int kddip_line_clip(vkvm_s3d_vertex *a, vkvm_s3d_vertex *b) {
    int far;
    for (far = 0; far <= 1; far++) {
        float da = far ? a->w - a->z : a->w + a->z;
        float db = far ? b->w - b->z : b->w + b->z;
        if (da < 0.0f && db < 0.0f) return 0;
        if (da < 0.0f || db < 0.0f) {
            vkvm_s3d_vertex *end = da < 0.0f ? a : b;
            *end = kddip_line_mix(a, b, da / (da - db));
            end->z = far ? end->w : -end->w;
        }
    }
    return a->w > 0.0f && b->w > 0.0f;
}

static int kddip_expand_point_line(const vkvm_s3d_vertex in[2], int nv,
                                  int vw, int vh, vkvm_s3d_vertex out[4]) {
    vkvm_s3d_vertex a = in[0], b = in[nv - 1];
    float dx, dy, length;
    int i;
    if (!kddip_line_clip(&a, &b)) return 0;
    /* Vertex positions are in NDC only after division by w. Measure the
     * segment in viewport pixels so diagonal strokes keep a constant width. */
    dx = (b.x / b.w - a.x / a.w) * vw;
    dy = (b.y / b.w - a.y / a.w) * vh;
    length = sqrtf(dx * dx + dy * dy);
    if (length < 1e-5f) {
        const vkvm_s3d_vertex *nearest = a.z / a.w <= b.z / b.w ? &a : &b;
        for (i = 0; i < 4; i++) {
            out[i] = *nearest;
            out[i].x += (i & 1 ? 1.0f : -1.0f) * nearest->w / vw;
            out[i].y += (i & 2 ? 1.0f : -1.0f) * nearest->w / vh;
        }
    } else {
        /* NDC runs from -1 to 1, so a half-pixel offset is 1 / viewport. */
        float x = -dy / length / vw, y = dx / length / vh;
        for (i = 0; i < 4; i++) {
            const vkvm_s3d_vertex *v = i < 2 ? &a : &b;
            float sign = i & 1 ? 1.0f : -1.0f;
            out[i] = *v;
            out[i].x += sign * x * v->w;
            out[i].y += sign * y * v->w;
        }
    }
    return 1;
}

#endif
