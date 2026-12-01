/*
 * m3g: JSR-184 (Mobile 3D Graphics) files loaded into a scene and drawn through soft3d.
 *
 * Written from the JSR-184 file format specification (version 1.0) and the API's
 * documented constants. The loader reads every object type the format defines; the
 * renderer draws what a static scene needs -- World, Group, Mesh (and the mesh part of
 * MorphingMesh and SkinnedMesh), Camera, Light, Appearance, Material, Texture2D,
 * PolygonMode, CompositingMode, Background -- and ignores animation, fog, sprites, morph
 * targets and skinning for now. What is left out is listed in docs/SOFT3D.md.
 *
 * Objects are kept in the file's own index order (1 = the header); a reference is an
 * index into that table, and the loader has already checked that it points backwards and
 * at an object of the right type.
 *
 * MEMORY: everything, including decompressed sections, comes from a caller-provided
 * arena, as in micro3d.c. A load that does not fit fails with VKVM_M3D_ERR_NOMEM and
 * leaves the arena as it was.
 */
#ifndef VKVM_M3G_H
#define VKVM_M3G_H

#include <stddef.h>
#include <stdint.h>

#include "vkvm_soft3d.h"
#include "vkvm_micro3d.h"   /* vkvm_m3d_arena and the error codes */

#ifdef __cplusplus
extern "C" {
#endif

/* Object types (file format section 12). */
enum {
    M3G_HEADER = 0, M3G_ANIMATION_CONTROLLER = 1, M3G_ANIMATION_TRACK = 2, M3G_APPEARANCE = 3,
    M3G_BACKGROUND = 4, M3G_CAMERA = 5, M3G_COMPOSITING_MODE = 6, M3G_FOG = 7,
    M3G_POLYGON_MODE = 8, M3G_GROUP = 9, M3G_IMAGE2D = 10, M3G_TRIANGLE_STRIP_ARRAY = 11,
    M3G_LIGHT = 12, M3G_MATERIAL = 13, M3G_MESH = 14, M3G_MORPHING_MESH = 15,
    M3G_SKINNED_MESH = 16, M3G_TEXTURE2D = 17, M3G_SPRITE3D = 18, M3G_KEYFRAME_SEQUENCE = 19,
    M3G_VERTEX_ARRAY = 20, M3G_VERTEX_BUFFER = 21, M3G_WORLD = 22, M3G_EXTERNAL = 255
};

/* API constants used in the file. */
#define M3G_CAMERA_GENERIC      48
#define M3G_CAMERA_PARALLEL     49
#define M3G_CAMERA_PERSPECTIVE  50
#define M3G_BLEND_ALPHA         64
#define M3G_BLEND_ALPHA_ADD     65
#define M3G_BLEND_MODULATE      66
#define M3G_BLEND_MODULATE_X2   67
#define M3G_BLEND_REPLACE       68
#define M3G_IMAGE_ALPHA         96
#define M3G_IMAGE_LUMINANCE     97
#define M3G_IMAGE_LUMINANCE_ALPHA 98
#define M3G_IMAGE_RGB           99
#define M3G_IMAGE_RGBA          100
#define M3G_LIGHT_AMBIENT       128
#define M3G_LIGHT_DIRECTIONAL   129
#define M3G_LIGHT_OMNI          130
#define M3G_LIGHT_SPOT          131
#define M3G_CULL_BACK           160
#define M3G_CULL_FRONT          161
#define M3G_CULL_NONE           162
#define M3G_SHADE_FLAT          164
#define M3G_SHADE_SMOOTH        165
#define M3G_WINDING_CCW         168
#define M3G_WINDING_CW          169
#define M3G_FUNC_ADD            224
#define M3G_FUNC_BLEND          225
#define M3G_FUNC_DECAL          226
#define M3G_FUNC_MODULATE       227
#define M3G_FUNC_REPLACE        228
#define M3G_WRAP_CLAMP          240
#define M3G_WRAP_REPEAT         241

typedef struct vkvm_m3g_node vkvm_m3g_node;

typedef struct {
    float m[16];        /* row-major, column vectors, as Transform.get() */
} vkvm_m3g_matrix;

typedef struct {
    uint8_t  format;
    int      width, height;
    vkvm_s3d_texture tex;   /* converted for soft3d: RGB565, or empty if not a power of two */
} vkvm_m3g_image;

typedef struct {
    uint8_t  size;          /* 1 or 2 bytes per component */
    uint8_t  components;    /* 2..4 */
    uint16_t count;
    int16_t *data;          /* count * components, widened to int16 (bytes stay signed) */
} vkvm_m3g_array;

typedef struct {
    uint8_t  default_rgba[4];
    const vkvm_m3g_array *positions, *normals, *colors, *texcoords;
    float    pos_bias[3], pos_scale;
    float    tex_bias[3], tex_scale;
} vkvm_m3g_vertices;

typedef struct {
    uint32_t  count;        /* indices after expanding implicit ones */
    uint32_t *indices;
    uint32_t  nstrips;
    uint32_t *strips;
} vkvm_m3g_strips;

typedef struct {
    uint8_t ambient[3], diffuse[4], emissive[3], specular[3];
    float   shininess;
    int     vertex_color_tracking;
} vkvm_m3g_material;

typedef struct {
    int     depth_test, depth_write, color_write;
    uint8_t blending;
    uint8_t alpha_threshold;
} vkvm_m3g_compositing;

typedef struct {
    uint8_t culling, shading, winding;
    int     two_sided_lighting;
} vkvm_m3g_polygon_mode;

typedef struct {
    vkvm_m3g_matrix transform;  /* the texture's own (Transformable) matrix */
    const vkvm_m3g_image *image;
    uint8_t blend_color[3];
    uint8_t blending, wrap_s, wrap_t;
} vkvm_m3g_texture;

typedef struct {
    int     layer;
    const vkvm_m3g_compositing  *compositing;
    const vkvm_m3g_polygon_mode *polygon_mode;
    const vkvm_m3g_material     *material;
    const vkvm_m3g_texture      *texture;   /* unit 0 only */
} vkvm_m3g_appearance;

typedef struct {
    uint8_t color[4];
    int     depth_clear, color_clear;
} vkvm_m3g_background;

/* Nodes: everything in the scene graph shares this header. */
struct vkvm_m3g_node {
    uint8_t  type;
    int      rendering_enabled;
    float    alpha_factor;
    uint32_t scope;
    vkvm_m3g_matrix local;          /* Transformable: T R S M */
    const vkvm_m3g_node *parent;
    /* Group, World */
    uint32_t nchildren;
    const vkvm_m3g_node **children;
    /* World */
    const vkvm_m3g_node *active_camera;
    const vkvm_m3g_background *background;
    /* Mesh and its subclasses */
    const vkvm_m3g_vertices *vertices;
    uint32_t nsub;
    const vkvm_m3g_strips **sub_strips;
    const vkvm_m3g_appearance **sub_appearance;
    /* Camera */
    uint8_t projection;
    float   fovy, aspect, znear, zfar;
    vkvm_m3g_matrix proj;           /* GENERIC */
    /* Light */
    uint8_t light_mode;
    uint8_t light_color[3];
    float   intensity, att_constant, att_linear, att_quadratic, spot_angle, spot_exponent;
};

typedef struct {
    uint32_t  count;        /* objects, the header included; index 0 is unused */
    uint8_t  *types;        /* per index */
    void    **objects;      /* per index; NULL for types this code keeps no data for */
} vkvm_m3g_file;

/** Loads a whole .m3g file. External references are VKVM_M3D_ERR_UNSUPPORTED. */
int vkvm_m3g_load(vkvm_m3g_file *f, const uint8_t *data, size_t len, vkvm_m3d_arena *a);

/** The last World in the file, or NULL. Files commonly hold exactly one, last. */
const vkvm_m3g_node *vkvm_m3g_find_world(const vkvm_m3g_file *f);

/**
 * Draws a World with its active camera into the target's viewport (s->vx..). Clears with
 * the World's Background if it has one. Returns pixels written, or -1 if there is no
 * usable camera.
 */
long vkvm_m3g_render_world(const vkvm_s3d_target *t, const vkvm_s3d_state *s,
                           const vkvm_m3g_node *world);

/** World matrix of a node: the product of the local matrices from the root down. */
void vkvm_m3g_world_matrix(const vkvm_m3g_node *n, vkvm_m3g_matrix *out);

#ifdef __cplusplus
}
#endif

#endif /* VKVM_M3G_H */
