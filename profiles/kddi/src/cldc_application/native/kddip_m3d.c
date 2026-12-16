/*
 * KDDI profile (KDDIP): native side of com.jblend.graphics.m3d.Renderer.
 * Part of micromidp, GPL-2.0-only.
 *
 * The Java side hands over one int[] of state (layout: Renderer.P_*) and the object's
 * data. Figures (MBAC, MTRA, BMP) are parsed here on every draw into a temporary arena
 * and drawn with javacall/implementation/soft3d (micro3d.c, soft3d.c) straight into the
 * Graphics' target, whose pixels are RGB565 like soft3d's. Nothing is cached between
 * draws, so no native object outlives a Java one.
 *
 * PROJECTION. The engine's view space is +x right, +y down, +z away from the eye, and the
 * screen is +x right, +y down with the origin at the top left (MascotCapsule V3
 * programming manual, 2.4). A view-space point (X, Y, Z) lands on screen at
 *   perspective (field of view a, 4096 to a turn, across the target's width):
 *     sx = cx + X * f / Z,  sy = cy + Y * f / Z,  f = (W / 2) / tan(a * pi / 4096)
 *   perspective (width w, height h of the projection plane at the near distance n):
 *     sx = cx + X * W * n / (w * Z),  sy = cy + Y * H * n / (h * Z)
 *   parallel scale (sx, sy):  sx = cx + X * sx / 4096,  sy = cy + Y * sy / 4096
 *   parallel size (w, h):     sx = cx + X * W / w,      sy = cy + Y * H / h
 * where (cx, cy) is RenderContext3D's screen centre and W x H the target. Using the
 * target's width for the field of view, and reading w and h as plain model units, are
 * this implementation's reading; the Javadoc does not say.
 */
#include <kni.h>
#include <commonKNIMacros.h>
#include <ROMStructs.h>
#include <midpMalloc.h>
#include <gxapi_graphics.h>
#include <gxj_putpixel.h>

#include <limits.h>
#include <math.h>
#include <string.h>

#include "vkvm_micro3d.h"

extern gxj_screen_buffer *gxj_get_image_screen_buffer_impl(const java_imagedata *img,
                                                           gxj_screen_buffer *sbuf,
                                                           jobject graphics);

/* Renderer.P_* */
enum {
    P_PROJ = 0, P_NEAR = 1, P_FAR = 2, P_A = 3, P_B = 4, P_CX = 5, P_CY = 6, P_CLIP = 7,
    P_CTX_FLAGS = 11, P_AMBIENT = 12, P_DIFFUSE = 13, P_LIGHT = 14, P_TOON = 17,
    P_VIEW = 20, P_MODEL = 32, P_OBJ_FLAGS = 44, P_BLEND = 45, P_PATTERN = 46,
    P_ACTION = 47, P_FRAME = 48, P_TYPE = 49, P_COUNT = 50, P_PARAM = 51, P_SIZE = 52
};
enum { PROJ_PARALLEL_SCALE, PROJ_PARALLEL_WH, PROJ_PERSPECTIVE_FOV, PROJ_PERSPECTIVE_WH };
#define CTX_LIGHTING     1
#define CTX_TRANSPARENT  8
#define OBJ_LIGHTING     1
#define OBJ_COLOR_KEY    4

/* Primitive constants (com.jblend.graphics.m3d.Primitive). */
#define NORMAL_PER_FACE      1
#define NORMAL_PER_VERTEX    2
#define COLOR_PER_FACE       4
#define COLOR_PER_VERTEX     8
#define TEXCOORD_PER_VERTEX  16

/*
 * This is the runtime target compiler's OS, not the build host or display
 * backend. Only the Linux ports use the Java heap for per-target depth.
 */
#if defined(__linux__) && !defined(__ANDROID__)
#define KDDIP_JAVA_DEPTH 1
#else
#define KDDIP_JAVA_DEPTH 0
static uint16_t *depth_buf;
static int depth_w, depth_h;
#endif

KNIEXPORT KNI_RETURNTYPE_BOOLEAN
KNIDECL(com_jblend_graphics_m3d_Renderer_nUseJavaDepth) {
    KNI_ReturnBoolean(KDDIP_JAVA_DEPTH ? KNI_TRUE : KNI_FALSE);
}

/* The pixels Graphics g draws to. */
static int target_of(jobject g, vkvm_s3d_target *t) {
    gxj_screen_buffer sb, *s;
    java_imagedata *img = GXAPI_GET_GRAPHICS_PTR(g)->img != NULL
                        ? GXAPI_GET_GRAPHICS_PTR(g)->img->imageData : NULL;
    s = gxj_get_image_screen_buffer_impl(img, &sb, NULL);
    if (s == NULL) {
        s = &gxj_system_screen_buffer;
    }
    if (s->pixelData == NULL || s->width <= 0 || s->height <= 0) {
        return 0;
    }
    t->color = (uint16_t *) s->pixelData;
    t->width = s->width;
    t->height = s->height;
    t->stride = s->width;
#if KDDIP_JAVA_DEPTH
    t->depth = NULL;
#else
    if (depth_w != s->width || depth_h != s->height || depth_buf == NULL) {
        if (depth_buf) midpFree(depth_buf);
        depth_buf = (uint16_t *) midpMalloc((size_t) s->width * s->height * 2);
        depth_w = depth_buf ? s->width : 0;
        depth_h = depth_buf ? s->height : 0;
        if (depth_buf) memset(depth_buf, 0xFF, (size_t) depth_w * depth_h * 2);
    }
    t->depth = depth_buf;
#endif
    return 1;
}

KNIEXPORT KNI_RETURNTYPE_VOID
KNIDECL(com_jblend_graphics_m3d_Renderer_nBegin) {
#if !KDDIP_JAVA_DEPTH
    vkvm_s3d_target t;
    KNI_StartHandles(1);
    KNI_DeclareHandle(g);
    KNI_GetParameterAsObject(1, g);
    if (!KNI_IsNullHandle(g) && target_of(g, &t) && t.depth) {
        memset(t.depth, 0xFF, (size_t) t.width * t.height * 2);
    }
    KNI_EndHandles();
#endif
    KNI_ReturnVoid();
}

#if KDDIP_JAVA_DEPTH
/* Width and height are both needed: a rotation can leave the pixel count unchanged. */
static jlong target_extent(const vkvm_s3d_target *t) {
    if ((uint64_t) t->width * (uint64_t) t->height > INT_MAX) return 0;
    return (jlong) (((uint64_t) t->width << 32) | (uint32_t) t->height);
}
#endif

KNIEXPORT KNI_RETURNTYPE_LONG
KNIDECL(com_jblend_graphics_m3d_Renderer_nTargetExtent) {
    jlong extent = 0;
#if KDDIP_JAVA_DEPTH
    vkvm_s3d_target t;
    KNI_StartHandles(1);
    KNI_DeclareHandle(g);
    KNI_GetParameterAsObject(1, g);
    if (!KNI_IsNullHandle(g) && target_of(g, &t)) extent = target_extent(&t);
    KNI_EndHandles();
#endif
    KNI_ReturnLong(extent);
}

KNIEXPORT KNI_RETURNTYPE_VOID
KNIDECL(com_jblend_graphics_m3d_Renderer_nClearDepth) {
#if KDDIP_JAVA_DEPTH
    KNI_StartHandles(1);
    KNI_DeclareHandle(depth);
    KNI_GetParameterAsObject(1, depth);
    if (!KNI_IsNullHandle(depth)) {
        memset(JavaShortArray(depth), 0xFF, (size_t) KNI_GetArrayLength(depth) * sizeof(jshort));
    }
    KNI_EndHandles();
#endif
    KNI_ReturnVoid();
}

/* 3x4 fixed point (4096 = 1.0 in the 3x3, model units in the last column) to a mat4. */
static void affine_to_mat4(const jint *a, vkvm_s3d_mat4 *m) {
    int i;
    vkvm_s3d_identity(m);
    for (i = 0; i < 12; i++) {
        m->m[i] = (i & 3) == 3 ? (float) a[i] : (float) a[i] / 4096.0f;
    }
}

/*
 * View space to soft3d clip space, so that soft3d's viewport mapping over (vx, vy, vw, vh)
 * puts each point where the engine would (see the comment at the top).
 */
static void projection(const jint *p, int W, int H, int vx, int vy, int vw, int vh,
                       vkvm_s3d_mat4 *m) {
    float cx = (float) p[P_CX], cy = (float) p[P_CY];
    /* NDC x = 2 (sx - vx) / vw - 1, NDC y = 1 - 2 (sy - vy) / vh */
    float ox = 2.0f * (cx - vx) / vw - 1.0f, oy = 1.0f - 2.0f * (cy - vy) / vh;
    int i;
    for (i = 0; i < 16; i++) m->m[i] = 0.0f;
    if (p[P_PROJ] == PROJ_PERSPECTIVE_FOV || p[P_PROJ] == PROJ_PERSPECTIVE_WH) {
        float n = (float) p[P_NEAR], f = (float) p[P_FAR], kx, ky;
        if (p[P_PROJ] == PROJ_PERSPECTIVE_FOV) {
            float t = tanf((float) p[P_A] * 3.14159265f / 4096.0f);
            kx = ky = t > 0.0f ? (W * 0.5f) / t : 1.0f;
        } else {
            kx = p[P_A] > 0 ? W * n / (float) p[P_A] : 1.0f;
            ky = p[P_B] > 0 ? H * n / (float) p[P_B] : 1.0f;
        }
        /* clip = (2 k X / vw + o Z, -2 k Y / vh + o Z, A Z + B, Z) */
        m->m[0] = 2.0f * kx / vw;  m->m[2] = ox;
        m->m[5] = -2.0f * ky / vh; m->m[6] = oy;
        m->m[10] = (f + n) / (f - n);
        m->m[11] = -2.0f * f * n / (f - n);
        m->m[14] = 1.0f;
    } else {
        float kx, ky, far = p[P_FAR] > 0 ? (float) p[P_FAR] : 32767.0f;
        if (p[P_PROJ] == PROJ_PARALLEL_WH) {
            kx = p[P_A] > 0 ? (float) W / p[P_A] : 1.0f;
            ky = p[P_B] > 0 ? (float) H / p[P_B] : 1.0f;
        } else {
            kx = (float) p[P_A] / 4096.0f;
            ky = (float) p[P_B] / 4096.0f;
        }
        m->m[0] = 2.0f * kx / vw;  m->m[3] = ox;
        m->m[5] = -2.0f * ky / vh; m->m[7] = oy;
        m->m[10] = 2.0f / far;     m->m[11] = -1.0f;    /* depth 0 .. far */
        m->m[15] = 1.0f;
    }
}

typedef struct {
    vkvm_s3d_target t;
    vkvm_s3d_state  s;
    vkvm_s3d_mat4   mvp;
    vkvm_s3d_mat4   model;
} setup;

/* Target, viewport (the clip rect within the Graphics' clip) and the combined matrix. */
static int prepare(jobject g, const jint *p, setup *u) {
    java_graphics *jg = GXAPI_GET_GRAPHICS_PTR(g);
    int x0, y0, x1, y1;
    vkvm_s3d_mat4 view, proj;
    if (!target_of(g, &u->t)) return 0;
    x0 = jg->clipX1; y0 = jg->clipY1; x1 = jg->clipX2; y1 = jg->clipY2;
    if (p[P_CLIP + 2] >= 0) {
        if (p[P_CLIP] > x0) x0 = p[P_CLIP];
        if (p[P_CLIP + 1] > y0) y0 = p[P_CLIP + 1];
        if (p[P_CLIP] + p[P_CLIP + 2] < x1) x1 = p[P_CLIP] + p[P_CLIP + 2];
        if (p[P_CLIP + 1] + p[P_CLIP + 3] < y1) y1 = p[P_CLIP + 1] + p[P_CLIP + 3];
    }
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > u->t.width) x1 = u->t.width;
    if (y1 > u->t.height) y1 = u->t.height;
    if (x1 <= x0 || y1 <= y0) return 0;

    vkvm_s3d_state_init(&u->s, &u->t);
    u->s.vx = x0; u->s.vy = y0; u->s.vw = x1 - x0; u->s.vh = y1 - y0;
    affine_to_mat4(p + P_MODEL, &u->model);
    affine_to_mat4(p + P_VIEW, &view);
    projection(p, u->t.width, u->t.height, x0, y0, x1 - x0, y1 - y0, &proj);
    vkvm_s3d_mul(&u->mvp, &view, &u->model);
    vkvm_s3d_mul(&u->mvp, &proj, &u->mvp);
    return 1;
}

/*
 * The light, as a unit vector towards it in the object's own space. The direction given
 * to Lights is taken to be the direction the light travels, in world space (inferred).
 */
static void light_in_model(const jint *p, const vkvm_s3d_mat4 *model, float out[3]) {
    float lx = -(float) p[P_LIGHT], ly = -(float) p[P_LIGHT + 1], lz = -(float) p[P_LIGHT + 2];
    float x, y, z, len;
    const float *m = model->m;
    /* inverse rotation: the transpose, assuming the model matrix has no shear */
    x = m[0] * lx + m[4] * ly + m[8] * lz;
    y = m[1] * lx + m[5] * ly + m[9] * lz;
    z = m[2] * lx + m[6] * ly + m[10] * lz;
    len = sqrtf(x * x + y * y + z * z);
    if (len > 0.0f) { x /= len; y /= len; z /= len; }
    out[0] = x; out[1] = y; out[2] = z;
}

static int texture_count(jobject textures) {
    return KNI_IsNullHandle(textures) ? 0 : (int) KNI_GetArrayLength(textures);
}

/* Loads every texture of the Object[] of byte[] into the arena; unreadable ones stay empty. */
static void load_textures(jobject textures, jobject elem, vkvm_s3d_texture *tex, int n,
                          vkvm_m3d_arena *a) {
    int i;
    for (i = 0; i < n; i++) {
        memset(&tex[i], 0, sizeof tex[i]);
        KNI_GetObjectArrayElement(textures, i, elem);
        if (!KNI_IsNullHandle(elem)) {
            (void) vkvm_m3d_bmp_load(&tex[i], (const uint8_t *) JavaByteArray(elem),
                                     (size_t) KNI_GetArrayLength(elem), a);
        }
    }
}

static long texture_bytes(jobject textures, jobject elem, int n) {
    vkvm_m3d_arena count;
    vkvm_s3d_texture t;
    int i;
    vkvm_m3d_arena_init(&count, NULL, 0);
    for (i = 0; i < n; i++) {
        KNI_GetObjectArrayElement(textures, i, elem);
        if (!KNI_IsNullHandle(elem)) {
            (void) vkvm_m3d_bmp_load(&t, (const uint8_t *) JavaByteArray(elem),
                                     (size_t) KNI_GetArrayLength(elem), &count);
        }
    }
    return (long) count.used + 8L * n;
}

#define MAX_TEX 16

static void draw_figure(setup *u, const jint *p, jobject fig, jobject act, jobject textures,
                        jobject elem) {
    const uint8_t *fd = (const uint8_t *) JavaByteArray(fig);
    size_t fl = (size_t) KNI_GetArrayLength(fig);
    long need = vkvm_m3d_figure_bytes(fd, fl);
    vkvm_m3d_arena count, a;
    vkvm_m3d_figure f;
    vkvm_m3d_actions ac;
    vkvm_s3d_texture tex[MAX_TEX];
    vkvm_m3d_render r;
    int ntex = texture_count(textures), have_act = 0;
    void *mem;
    float (*bones)[12];
    float (*xyz)[3];
    float (*nrm)[3];

    if (need < 0) return;
    if (ntex > MAX_TEX) ntex = MAX_TEX;
    vkvm_m3d_arena_init(&count, NULL, 0);
    if (!KNI_IsNullHandle(act)
        && vkvm_m3d_actions_load(&ac, (const uint8_t *) JavaByteArray(act),
                                 (size_t) KNI_GetArrayLength(act), &count) == VKVM_M3D_OK) {
        have_act = 1;
    }
    need += (long) count.used + texture_bytes(textures, elem, ntex) + 64;
    mem = midpMalloc((size_t) need);
    if (!mem) return;
    vkvm_m3d_arena_init(&a, mem, (size_t) need);
    if (vkvm_m3d_figure_load(&f, fd, fl, &a) != VKVM_M3D_OK) goto done;
    if (have_act && vkvm_m3d_actions_load(&ac, (const uint8_t *) JavaByteArray(act),
                                          (size_t) KNI_GetArrayLength(act), &a)
                    != VKVM_M3D_OK) {
        have_act = 0;
    }
    load_textures(textures, elem, tex, ntex, &a);

    bones = (float (*)[12]) midpMalloc(sizeof(float[12]) * (size_t) f.num_bones);
    xyz = (float (*)[3]) midpMalloc(sizeof(float[3]) * (size_t) f.num_vertices);
    nrm = (float (*)[3]) midpMalloc(sizeof(float[3]) * (size_t) f.num_vertices);
    if (bones && xyz && nrm) {
        vkvm_m3d_pose(&f, have_act ? &ac : NULL, p[P_ACTION], p[P_FRAME], bones);
        vkvm_m3d_skin(&f, (const float (*)[12]) bones, xyz, f.normals ? nrm : NULL);
        memset(&r, 0, sizeof r);
        r.mvp = &u->mvp;
        r.textures = tex;
        r.num_textures = ntex;
        r.pattern = (uint32_t) p[P_PATTERN]
                  | (have_act ? vkvm_m3d_action_pattern(&ac, p[P_ACTION], p[P_FRAME]) : 0);
        r.lighting = (p[P_CTX_FLAGS] & CTX_LIGHTING) != 0;
        light_in_model(p, &u->model, r.light_dir);
        r.ambient = p[P_AMBIENT] / 4096.0f;
        r.diffuse = p[P_DIFFUSE] / 4096.0f;
        r.semi_transparent = (p[P_CTX_FLAGS] & CTX_TRANSPARENT) != 0;
        r.cull = 1;
        r.depth = 1;
        (void) vkvm_m3d_draw(&u->t, &u->s, &f, (const float (*)[3]) xyz,
                             f.normals ? (const float (*)[3]) nrm : NULL, &r);
    }
    if (bones) midpFree(bones);
    if (xyz) midpFree(xyz);
    if (nrm) midpFree(nrm);
done:
    midpFree(mem);
}

static void unpack_rgb(jint c, vkvm_s3d_vertex *v, float l) {
    v->r = (uint8_t) (((c >> 16) & 255) * l);
    v->g = (uint8_t) (((c >> 8) & 255) * l);
    v->b = (uint8_t) ((c & 255) * l);
}

/*
 * Points and lines become small screen-space quads: the clip-space position is divided
 * out and offset by whole pixels. Triangles and quads go to soft3d as they are; a quad's
 * corners are taken in strip order a, b, c, d as figures store them (inferred).
 */
static void draw_primitives(setup *u, const jint *p, jobject vtx, jobject nrm_h,
                            jobject col_h, jobject uv_h, jobject textures, jobject elem) {
    int type = p[P_TYPE], num = p[P_COUNT], param = p[P_PARAM], nv = type, i, k;
    const jint *v = JavaIntArray(vtx);
    const jint *nrm = KNI_IsNullHandle(nrm_h) ? NULL : JavaIntArray(nrm_h);
    const jint *col = KNI_IsNullHandle(col_h) ? NULL : JavaIntArray(col_h);
    const jint *uv = KNI_IsNullHandle(uv_h) ? NULL : JavaIntArray(uv_h);
    vkvm_s3d_texture tex;
    void *mem = NULL;
    int lit = (p[P_CTX_FLAGS] & CTX_LIGHTING) && (p[P_OBJ_FLAGS] & OBJ_LIGHTING) && nrm;
    float light[3];
    static const uint8_t blend_of[4] = {
        VKVM_S3D_BLEND_REPLACE, VKVM_S3D_BLEND_HALF, VKVM_S3D_BLEND_ADD, VKVM_S3D_BLEND_SUB
    };

    if ((long) KNI_GetArrayLength(vtx) < (long) num * nv * 3) return;
    memset(&tex, 0, sizeof tex);
    if (uv && texture_count(textures) > 0) {
        long need = texture_bytes(textures, elem, 1) + 16;
        vkvm_m3d_arena a;
        mem = midpMalloc((size_t) need);
        if (mem) {
            vkvm_m3d_arena_init(&a, mem, (size_t) need);
            load_textures(textures, elem, &tex, 1, &a);
        }
    }
    light_in_model(p, &u->model, light);
    u->s.flags = VKVM_S3D_PERSPECTIVE | VKVM_S3D_GOURAUD | VKVM_S3D_DEPTH_TEST
               | VKVM_S3D_DEPTH_WRITE;
    u->s.cull = VKVM_S3D_CULL_NONE;
    u->s.blend = (p[P_CTX_FLAGS] & CTX_TRANSPARENT)
               ? blend_of[((unsigned) p[P_BLEND] >> 5) & 3] : VKVM_S3D_BLEND_REPLACE;
    u->s.texture = tex.texels ? &tex : NULL;
    if (u->s.texture && lit) u->s.flags |= VKVM_S3D_MODULATE;
    if (u->s.texture && (p[P_OBJ_FLAGS] & OBJ_COLOR_KEY)) u->s.flags |= VKVM_S3D_COLOR_KEY;

    for (i = 0; i < num; i++) {
        vkvm_s3d_vertex q[4];
        for (k = 0; k < nv; k++) {
            const jint *pt = v + (i * nv + k) * 3;
            float l = 1.0f;
            vkvm_s3d_transform(&u->mvp, (float) pt[0], (float) pt[1], (float) pt[2], &q[k]);
            if (lit) {
                const jint *n = (param & NORMAL_PER_VERTEX) ? nrm + (i * nv + k) * 3
                                                             : nrm + i * 3;
                float nx = (float) n[0], ny = (float) n[1], nz = (float) n[2];
                float len = sqrtf(nx * nx + ny * ny + nz * nz), d = 0.0f;
                if (len > 0.0f) d = (nx * light[0] + ny * light[1] + nz * light[2]) / len;
                l = p[P_AMBIENT] / 4096.0f + (d > 0.0f ? d : 0.0f) * p[P_DIFFUSE] / 4096.0f;
                if (l > 1.0f) l = 1.0f;
            }
            if (col) {
                unpack_rgb((param & COLOR_PER_VERTEX) ? col[i * nv + k] : col[i], &q[k], l);
            } else {
                q[k].r = q[k].g = q[k].b = (uint8_t) (255.0f * l);
            }
            if (uv) {
                q[k].u = (float) uv[(i * nv + k) * 2];
                q[k].v = (float) uv[(i * nv + k) * 2 + 1];
            }
        }
        if (nv >= 3) {
            vkvm_s3d_triangle(&u->t, &u->s, &q[0], &q[1], &q[2]);
            if (nv == 4) vkvm_s3d_triangle(&u->t, &u->s, &q[2], &q[1], &q[3]);
        } else {
            /* points and lines: one pixel wide, at the projected depth */
            float sx[2], sy[2], sz[2], hw = 1.0f / u->s.vw, hh = 1.0f / u->s.vh;
            vkvm_s3d_vertex r[4];
            int ok = 1;
            for (k = 0; k < nv; k++) {
                if (q[k].w <= 0.0f) { ok = 0; break; }
                sx[k] = q[k].x / q[k].w;
                sy[k] = q[k].y / q[k].w;
                sz[k] = q[k].z / q[k].w;
            }
            if (!ok) continue;
            if (nv == 1) { sx[1] = sx[0]; sy[1] = sy[0]; sz[1] = sz[0]; }
            for (k = 0; k < 4; k++) {
                int e = k >> 1;
                r[k] = q[nv == 1 ? 0 : e];
                r[k].w = 1.0f;
                r[k].z = sz[e];
                r[k].x = sx[e] + ((k & 1) ? hw : -hw);
                r[k].y = sy[e] + (nv == 1 ? ((k & 2) ? hh : -hh) : ((k & 1) ? hh : -hh));
            }
            vkvm_s3d_triangle(&u->t, &u->s, &r[0], &r[1], &r[2]);
            vkvm_s3d_triangle(&u->t, &u->s, &r[2], &r[1], &r[3]);
        }
    }
    if (mem) midpFree(mem);
}

KNIEXPORT KNI_RETURNTYPE_VOID
KNIDECL(com_jblend_graphics_m3d_Renderer_nRender) {
    setup u;
#if KDDIP_JAVA_DEPTH
    jlong extent = KNI_GetParameterAsLong(11);
    KNI_StartHandles(11);
#else
    KNI_StartHandles(10);
#endif
    KNI_DeclareHandle(g);
    KNI_DeclareHandle(params);
    KNI_DeclareHandle(fig);
    KNI_DeclareHandle(act);
    KNI_DeclareHandle(textures);
    KNI_DeclareHandle(vtx);
    KNI_DeclareHandle(nrm);
    KNI_DeclareHandle(col);
    KNI_DeclareHandle(uv);
#if KDDIP_JAVA_DEPTH
    KNI_DeclareHandle(depth);
#endif
    KNI_DeclareHandle(elem);
    KNI_GetParameterAsObject(1, g);
    KNI_GetParameterAsObject(2, params);
    KNI_GetParameterAsObject(3, fig);
    KNI_GetParameterAsObject(4, act);
    KNI_GetParameterAsObject(5, textures);
    KNI_GetParameterAsObject(6, vtx);
    KNI_GetParameterAsObject(7, nrm);
    KNI_GetParameterAsObject(8, col);
    KNI_GetParameterAsObject(9, uv);
#if KDDIP_JAVA_DEPTH
    KNI_GetParameterAsObject(10, depth);
#endif

    if (!KNI_IsNullHandle(g) && !KNI_IsNullHandle(params)
        && KNI_GetArrayLength(params) >= P_SIZE) {
        const jint *p = JavaIntArray(params);
        if (prepare(g, p, &u)
#if KDDIP_JAVA_DEPTH
            && extent != 0 && target_extent(&u.t) == extent && !KNI_IsNullHandle(depth)
            && KNI_GetArrayLength(depth) == (jint) ((uint64_t) u.t.width * u.t.height)
#endif
            ) {
#if KDDIP_JAVA_DEPTH
            u.t.depth = (uint16_t *) JavaShortArray(depth);
#endif
            if (!KNI_IsNullHandle(fig)) {
                draw_figure(&u, p, fig, act, textures, elem);
            } else if (!KNI_IsNullHandle(vtx)) {
                draw_primitives(&u, p, vtx, nrm, col, uv, textures, elem);
            }
        }
    }
    KNI_EndHandles();
    KNI_ReturnVoid();
}
