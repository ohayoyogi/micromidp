/*
 * micro3d: the data of the Mascot Capsule V3 engine -- MBAC figures, MTRA action tables and
 * 8-bit BMP textures -- loaded, posed and drawn through soft3d.
 *
 * Two J2ME APIs sit on this engine: com.mascotcapsule.micro3d.v3 (Sony Ericsson and later
 * Japanese phones) and au's com.jblend.graphics.m3d (EZplus Phase 3, 2003-2004). Both read
 * the same files; what differs is the Java API and its constants, which belong to the layer
 * above. docs/SOFT3D.md has the evidence for that.
 *
 * WHERE THE FORMAT KNOWLEDGE COMES FROM
 *
 * HI Corporation documented the source formats (BAC and TRA) but not the binary MBAC and
 * MTRA that phones read. This implementation was written from the published descriptions of
 * the binary layout, cross-checked against real files, and contains no code from other
 * implementations. Where a detail is inferred rather than documented, the comment says so.
 *
 * MEMORY
 *
 * Nothing here allocates. Loaders take a caller-provided arena and carve everything out of
 * it; vkvm_m3d_figure_bytes() and a dry run of the action loader say how much is needed. A
 * figure's arrays point into the arena, never into the source bytes, so the source may be
 * freed after loading.
 */
#ifndef VKVM_MICRO3D_H
#define VKVM_MICRO3D_H

#include <stddef.h>
#include <stdint.h>

#include "vkvm_soft3d.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Results. Loaders return 0 or one of these. */
#define VKVM_M3D_OK              0
#define VKVM_M3D_ERR_FORMAT     -1  /* not this kind of file, or inconsistent */
#define VKVM_M3D_ERR_VERSION    -2  /* a version or encoding this code does not read */
#define VKVM_M3D_ERR_TRUNCATED  -3  /* ran past the end of the data */
#define VKVM_M3D_ERR_NOMEM      -4  /* the arena is too small */
#define VKVM_M3D_ERR_UNSUPPORTED -5 /* valid, but outside what is implemented */

/** A bump allocator over caller memory. A NULL base counts bytes without storing anything. */
typedef struct {
    uint8_t *base;
    size_t   size;
    size_t   used;
} vkvm_m3d_arena;

void vkvm_m3d_arena_init(vkvm_m3d_arena *a, void *base, size_t size);

/*
 * Polygon attributes, as the figure stores them. They correspond to the material settings
 * of the documented BAC format: blendMode, doubleFace, transparent, lighting, specular.
 */
#define VKVM_M3D_POLY_TRANSPARENT  0x0001u  /* palette index 0 is not drawn */
#define VKVM_M3D_POLY_BLEND_MASK   0x0006u
#define VKVM_M3D_POLY_BLEND_NORMAL 0x0000u
#define VKVM_M3D_POLY_BLEND_HALF   0x0002u
#define VKVM_M3D_POLY_BLEND_ADD    0x0004u
#define VKVM_M3D_POLY_BLEND_SUB    0x0006u
#define VKVM_M3D_POLY_DOUBLE_FACE  0x0010u
#define VKVM_M3D_POLY_LIGHTING     0x0020u
#define VKVM_M3D_POLY_SPECULAR     0x0040u
#define VKVM_M3D_POLY_TEXTURED     0x8000u  /* this implementation's: a T polygon, not C */

typedef struct {
    uint16_t flags;
    uint8_t  nverts;        /* 3 or 4 */
    uint8_t  texture;       /* textured polygons: index into the figure's textures */
    uint32_t pattern;       /* 0: always drawn; otherwise drawn when it meets the pattern */
    uint16_t v[4];          /* vertex indices; a quad is the strip a, b, c, d */
    uint8_t  uv[4][2];      /* textured: texel coordinates */
    uint8_t  rgb[3];        /* untextured: colour */
} vkvm_m3d_poly;

/** A bone: its vertices are the next nverts of the figure, in its own space. */
typedef struct {
    uint16_t nverts;
    int16_t  parent;        /* -1 for the root; otherwise an earlier bone */
    float    m[12];         /* 3x4, row-major: rotation and translation */
} vkvm_m3d_bone;

typedef struct {
    int version;            /* 2..5 */
    int num_vertices;
    int num_bones;
    int num_polys;
    int num_textures;       /* texture slots the polygons refer to */
    int num_patterns;
    int16_t       (*vertices)[3];
    int16_t       (*normals)[3];    /* NULL if the figure has none; length 4096 */
    vkvm_m3d_bone  *bones;
    vkvm_m3d_poly  *polys;
} vkvm_m3d_figure;

/** Bytes of arena vkvm_m3d_figure_load() will use, or a negative error. Reads the header only. */
long vkvm_m3d_figure_bytes(const uint8_t *data, size_t len);

int vkvm_m3d_figure_load(vkvm_m3d_figure *fig, const uint8_t *data, size_t len,
                         vkvm_m3d_arena *arena);

/* ---- action tables (MTRA) ----------------------------------------------------------------- */

typedef struct {
    uint16_t  count;
    uint16_t *keys;         /* frame numbers, ascending */
    int16_t (*v)[3];
} vkvm_m3d_track3;

typedef struct {
    uint16_t  count;
    uint16_t *keys;
    int16_t  *v;            /* angle, 4096 to a full turn */
} vkvm_m3d_track1;

typedef struct {
    uint8_t         type;   /* 0..6, see the loader */
    float           m[12];  /* type 0: the matrix */
    vkvm_m3d_track3 translate, scale, rotate;
    vkvm_m3d_track1 roll;
} vkvm_m3d_bone_action;

typedef struct {
    uint16_t              keyframes;
    vkvm_m3d_bone_action *bones;
    uint16_t              num_dynamic;     /* version 5: pattern changes */
    uint16_t             *dynamic_frame;
    uint32_t             *dynamic_pattern;
} vkvm_m3d_action;

typedef struct {
    int              version;
    int              num_actions;
    int              num_bones;
    vkvm_m3d_action *actions;
} vkvm_m3d_actions;

/** With arena->base NULL, only counts: arena->used is then the bytes a real load needs. */
int vkvm_m3d_actions_load(vkvm_m3d_actions *act, const uint8_t *data, size_t len,
                          vkvm_m3d_arena *arena);

/* ---- textures (BMP) ----------------------------------------------------------------------- */

/**
 * An uncompressed 8-bit BMP (BITMAPINFOHEADER or BITMAPCOREHEADER) as an INDEX8 texture with
 * an RGB565 palette, rows top-down. Width and height must be powers of two up to 256, which
 * is the engine's own limit; anything else is VKVM_M3D_ERR_UNSUPPORTED.
 */
int vkvm_m3d_bmp_load(vkvm_s3d_texture *tex, const uint8_t *data, size_t len,
                      vkvm_m3d_arena *arena);

/* ---- posing and drawing ------------------------------------------------------------------- */

/**
 * World matrices of every bone: parent * bone * action. act may be NULL (the rest pose).
 * frame is 16.16 fixed point, so 0x10000 is frame 1. bones_out has fig->num_bones entries.
 */
void vkvm_m3d_pose(const vkvm_m3d_figure *fig, const vkvm_m3d_actions *act, int action,
                   int32_t frame, float (*bones_out)[12]);

/** The pattern an action asks for at a frame (version 5), or 0 if it asks for none. */
uint32_t vkvm_m3d_action_pattern(const vkvm_m3d_actions *act, int action, int32_t frame);

/** Vertices (and normals, if both arrays are given) through their bones' world matrices. */
void vkvm_m3d_skin(const vkvm_m3d_figure *fig, const float (*bones)[12],
                   float (*xyz)[3], float (*nrm)[3]);

typedef struct {
    const vkvm_s3d_mat4    *mvp;           /* figure space to clip space */
    const vkvm_s3d_texture *textures;      /* fig->num_textures entries; may be NULL */
    int                     num_textures;
    uint32_t                pattern;       /* polygons whose pattern meets this are drawn */
    int                     lighting;      /* honour the polygons' lighting attribute */
    float                   light_dir[3];  /* unit vector towards the light, figure space */
    float                   ambient;       /* 0..1 */
    float                   diffuse;       /* 0..1 */
    int                     semi_transparent; /* honour blend modes; else draw them NORMAL */
    int                     cull;          /* cull back faces of single-sided polygons */
    int                     depth;         /* depth-test and write */
    int                     lighting_override; /* 0: asset, >0: on, <0: off */
    int                     blend_override;    /* 0: asset, 1..4: NORMAL/HALF/ADD/SUB */
} vkvm_m3d_render;

/** Draws a skinned figure. nrm may be NULL. Returns pixels written. */
long vkvm_m3d_draw(const vkvm_s3d_target *t, const vkvm_s3d_state *base,
                   const vkvm_m3d_figure *fig, const float (*xyz)[3], const float (*nrm)[3],
                   const vkvm_m3d_render *r);

#ifdef __cplusplus
}
#endif

#endif /* VKVM_MICRO3D_H */
