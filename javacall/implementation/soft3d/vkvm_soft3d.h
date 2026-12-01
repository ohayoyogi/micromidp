/*
 * soft3d: the triangle rasteriser shared by the 3D APIs.
 *
 * J2ME phones carried 3D through APIs that are not part of MIDP and do not agree with each
 * other: JSR-184 (M3G, a scene graph over float data) and the Mascot Capsule family,
 * including au's com.jblend.graphics.m3d (fixed-point, figures and action tables). Their
 * object models and file formats have to be written separately. What they share is the
 * bottom of the pipeline -- clip, project, cull, rasterise, depth-test, texture, blend --
 * and that is this file. An API layer above it turns its own objects into clip-space
 * triangles with lit vertex colours and texture coordinates; nothing here knows about
 * scenes, lights, bones or files.
 *
 * Portable C99. No board, no phoneME, no allocation: every buffer is the caller's, so a
 * target decides where colour and depth live (internal SRAM, PSRAM) and how big they are.
 *
 * FLOAT FOR GEOMETRY, FIXED POINT PER PIXEL
 *
 * Vertex transforms, clipping and triangle setup use single-precision float. Every target
 * this project ships to has a single-precision FPU (RP2350's Cortex-M33, ESP32-S3's LX7,
 * and the PC), and setup runs a handful of times per triangle. The per-pixel loop uses
 * int32 fixed point only, because it runs once per pixel and must not depend on FPU
 * latency. Perspective-correct texture coordinates are computed exactly every
 * VKVM_S3D_SPAN pixels and interpolated linearly in between, the usual trade on hardware
 * without a per-pixel divider.
 *
 * COORDINATES
 *
 * Positions arrive in clip space (x, y, z, w) and become NDC by dividing by w. The visible
 * volume is -w <= z <= w; triangles are clipped against those two planes only. X and Y are
 * not clipped: spans are clamped to the viewport instead, which costs nothing and leaves
 * float's range to absorb vertices far off screen. NDC y points up; the target's row 0 is
 * at the top. Pixel centres are at +0.5, and the fill rule is top-left, so two triangles
 * that share an edge cover every pixel along it exactly once.
 *
 * Front faces are counter-clockwise in NDC (y up), as in OpenGL and M3G.
 */
#ifndef VKVM_SOFT3D_H
#define VKVM_SOFT3D_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Pixels between exact perspective divisions. A power of two. */
#define VKVM_S3D_SPAN 16

/* RGB565, the framebuffer format of every target. */
#define VKVM_S3D_RGB565(r, g, b) \
    ((uint16_t) ((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | (((b) & 0xF8) >> 3)))

/** Where triangles are drawn. depth may be NULL, which disables depth testing and writes. */
typedef struct {
    uint16_t *color;        /* RGB565, row-major */
    uint16_t *depth;        /* 0 = near, 0xFFFF = far; same layout as color */
    int       width;
    int       height;
    int       stride;       /* in pixels, for both buffers */
} vkvm_s3d_target;

typedef enum {
    VKVM_S3D_TEX_RGB565 = 0,    /* texels are RGB565 */
    VKVM_S3D_TEX_INDEX8 = 1     /* texels are palette indices; palette is RGB565 */
} vkvm_s3d_texformat;

/**
 * A texture. Width and height are powers of two (given as log2) so that wrapping is a
 * mask. Both J2ME 3D families restrict textures to powers of two, so this costs nothing.
 */
typedef struct {
    const void     *texels;
    const uint16_t *palette;    /* INDEX8 only, 256 entries */
    uint8_t         format;     /* vkvm_s3d_texformat */
    uint8_t         log2_w;
    uint8_t         log2_h;
} vkvm_s3d_texture;

typedef enum {
    VKVM_S3D_CULL_NONE  = 0,
    VKVM_S3D_CULL_BACK  = 1,
    VKVM_S3D_CULL_FRONT = 2
} vkvm_s3d_cull;

/**
 * How a fragment combines with the pixel already there. HALF, ADD and SUB are the Mascot
 * Capsule blend modes; ALPHA uses the state's constant alpha, which is what M3G's ALPHA
 * blending reduces to for RGB565 textures without an alpha channel.
 */
typedef enum {
    VKVM_S3D_BLEND_REPLACE = 0,
    VKVM_S3D_BLEND_HALF    = 1,     /* (dst + src) / 2 */
    VKVM_S3D_BLEND_ADD     = 2,     /* dst + src, saturating */
    VKVM_S3D_BLEND_SUB     = 3,     /* dst - src, saturating */
    VKVM_S3D_BLEND_ALPHA   = 4      /* dst + (src - dst) * alpha / 255 */
} vkvm_s3d_blend;

/* State flags. */
#define VKVM_S3D_DEPTH_TEST   0x01u /* discard fragments not nearer than the stored depth */
#define VKVM_S3D_DEPTH_WRITE  0x02u /* store the fragment's depth when it is drawn */
#define VKVM_S3D_GOURAUD      0x04u /* interpolate vertex colours; otherwise vertex 0's */
#define VKVM_S3D_PERSPECTIVE  0x08u /* perspective-correct texture coordinates; else affine */
#define VKVM_S3D_MODULATE     0x10u /* texel * colour / 255; otherwise the texel alone */
#define VKVM_S3D_COLOR_KEY    0x20u /* INDEX8 texel 0 is transparent */
#define VKVM_S3D_TEX_CLAMP    0x40u /* clamp texture coordinates; otherwise wrap */

typedef struct {
    const vkvm_s3d_texture *texture;    /* NULL: untextured */
    uint32_t flags;
    uint8_t  cull;          /* vkvm_s3d_cull */
    uint8_t  blend;         /* vkvm_s3d_blend */
    uint8_t  alpha;         /* VKVM_S3D_BLEND_ALPHA only */
    /* Viewport inside the target, in pixels. Spans are also clamped to the target. */
    int vx, vy, vw, vh;
} vkvm_s3d_state;

/**
 * One vertex. u and v are in texels (so 0..width covers the texture once); colours are
 * 0..255 per channel.
 */
typedef struct {
    float   x, y, z, w;
    float   u, v;
    uint8_t r, g, b;
} vkvm_s3d_vertex;

/** Fills colour and depth. Either may be skipped by passing a NULL buffer in the target. */
void vkvm_s3d_clear(const vkvm_s3d_target *t, uint16_t color, uint16_t depth);

/** A state with sensible defaults for a viewport covering the whole target. */
void vkvm_s3d_state_init(vkvm_s3d_state *s, const vkvm_s3d_target *t);

/**
 * Draws one triangle. Returns the number of pixels written (after depth test, blending and
 * colour key), which the tests use and a caller may use as a cost measure.
 */
long vkvm_s3d_triangle(const vkvm_s3d_target *t, const vkvm_s3d_state *s,
                       const vkvm_s3d_vertex *a, const vkvm_s3d_vertex *b,
                       const vkvm_s3d_vertex *c);

/* ---- 4x4 matrices, row-major, column vectors: out = m * in ---- */

typedef struct {
    float m[16];
} vkvm_s3d_mat4;

void vkvm_s3d_identity(vkvm_s3d_mat4 *m);
/** out = a * b. out may alias either operand. */
void vkvm_s3d_mul(vkvm_s3d_mat4 *out, const vkvm_s3d_mat4 *a, const vkvm_s3d_mat4 *b);
void vkvm_s3d_translate(vkvm_s3d_mat4 *m, float x, float y, float z);
void vkvm_s3d_scale(vkvm_s3d_mat4 *m, float x, float y, float z);
/** Rotation by radians about a unit axis. */
void vkvm_s3d_rotate(vkvm_s3d_mat4 *m, float radians, float ax, float ay, float az);
/** OpenGL-style perspective: fovy in radians, depth range [near, far] to NDC [-1, 1]. */
void vkvm_s3d_perspective(vkvm_s3d_mat4 *m, float fovy, float aspect, float near, float far);
/** OpenGL-style orthographic projection. */
void vkvm_s3d_ortho(vkvm_s3d_mat4 *m, float left, float right, float bottom, float top,
                    float near, float far);
/** Transforms (x, y, z, 1) into clip space, writing x, y, z, w of the vertex. */
void vkvm_s3d_transform(const vkvm_s3d_mat4 *m, float x, float y, float z,
                        vkvm_s3d_vertex *out);

#ifdef __cplusplus
}
#endif

#endif /* VKVM_SOFT3D_H */
