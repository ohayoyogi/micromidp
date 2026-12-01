/*
 * Host regression tests for javacall/implementation/soft3d/{inflate,m3g,m3g_render}.c.
 *
 * Real .m3g content from games cannot be committed, so the tests assemble their own files
 * with a small writer that follows the JSR-184 file format specification, then check what
 * the loader reads back and what the renderer draws. Pass -o DIR to also write the
 * rendered scenes as PPM files.
 */
#include "vkvm_inflate.h"
#include "vkvm_m3g.h"
#include "zlib-vectors.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { \
    fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__, #x); \
    return 1; } } while (0)

static const char *out_dir;
static uint8_t arena_mem[4 << 20];

/* ---- inflate ------------------------------------------------------------------------------ */

static int test_inflate(void) {
    static uint8_t out[ZLIB_PLAIN_LEN];
    uint8_t bad[sizeof ZLIB_DYNAMIC];
    int i, crashes = 0;
    CHECK(vkvm_zlib_inflate(out, ZLIB_PLAIN_LEN, ZLIB_FIXED, sizeof ZLIB_FIXED) == 0);
    CHECK(vkvm_adler32(1, out, ZLIB_PLAIN_LEN) == ZLIB_PLAIN_ADLER);
    memset(out, 0, sizeof out);
    CHECK(vkvm_zlib_inflate(out, ZLIB_PLAIN_LEN, ZLIB_DYNAMIC, sizeof ZLIB_DYNAMIC) == 0);
    CHECK(vkvm_adler32(1, out, ZLIB_PLAIN_LEN) == ZLIB_PLAIN_ADLER);
    /* the wrong output length, a cut stream, a flipped bit: all rejected */
    CHECK(vkvm_zlib_inflate(out, ZLIB_PLAIN_LEN - 1, ZLIB_DYNAMIC, sizeof ZLIB_DYNAMIC) < 0);
    CHECK(vkvm_zlib_inflate(out, ZLIB_PLAIN_LEN, ZLIB_DYNAMIC, sizeof ZLIB_DYNAMIC - 5) < 0);
    for (i = 0; i < 2000; i++) {
        memcpy(bad, ZLIB_DYNAMIC, sizeof bad);
        bad[2 + (i * 7919) % (sizeof bad - 2)] ^= (uint8_t) (1u << (i % 8));
        crashes += vkvm_zlib_inflate(out, ZLIB_PLAIN_LEN, bad, sizeof bad) == 0
                   && vkvm_adler32(1, out, ZLIB_PLAIN_LEN) != ZLIB_PLAIN_ADLER;
    }
    CHECK(crashes == 0);    /* a corrupted stream never passes as good data */
    return 0;
}

/* ---- a writer for .m3g files -------------------------------------------------------------- */

typedef struct {
    uint8_t  buf[1 << 16];
    size_t   len;
    size_t   obj_at;        /* start of the open object's length field */
    uint32_t next;          /* index the next object will get */
} writer;

static void w8(writer *w, int v) { w->buf[w->len++] = (uint8_t) v; }
static void w16(writer *w, int v) { w8(w, v & 255); w8(w, (v >> 8) & 255); }
static void w32(writer *w, uint32_t v) { w16(w, (int) (v & 0xFFFF)); w16(w, (int) (v >> 16)); }
static void wf(writer *w, float f) { union { float f; uint32_t u; } c; c.f = f; w32(w, c.u); }

static uint32_t begin(writer *w, int type) {
    w8(w, type);
    w->obj_at = w->len;
    w32(w, 0);
    return w->next++;
}

static void end(writer *w) {
    uint32_t n = (uint32_t) (w->len - w->obj_at - 4);
    w->buf[w->obj_at] = (uint8_t) n;
    w->buf[w->obj_at + 1] = (uint8_t) (n >> 8);
    w->buf[w->obj_at + 2] = (uint8_t) (n >> 16);
    w->buf[w->obj_at + 3] = (uint8_t) (n >> 24);
}

static void object3d(writer *w) { w32(w, 0); w32(w, 0); w32(w, 0); }

static void transformable(writer *w, const float *trs) {
    object3d(w);
    if (trs) {      /* translation[3], scale[3], angle, axis[3] */
        int i;
        w8(w, 1);
        for (i = 0; i < 10; i++) wf(w, trs[i]);
    } else {
        w8(w, 0);
    }
    w8(w, 0);
}

static void node(writer *w, const float *trs) {
    transformable(w, trs);
    w8(w, 1); w8(w, 1); w8(w, 255); w32(w, 0xFFFFFFFFu); w8(w, 0);
}

/* Wraps the object bytes into a file: identifier, header section, one object section. */
static size_t finish(const writer *objs, int compress, uint8_t *file) {
    static const uint8_t ident[12] = {
        0xAB, 0x4A, 0x53, 0x52, 0x31, 0x38, 0x34, 0xBB, 0x0D, 0x0A, 0x1A, 0x0A
    };
    size_t n = 0, s, i, hdr_end;
    uint32_t a;
    memcpy(file, ident, 12);
    n = 12;
    /* section 0: the header object */
    s = n;
    file[n++] = 0;
    n += 8;
    file[n++] = 0;                          /* object type: header */
    file[n++] = 12; file[n++] = 0; file[n++] = 0; file[n++] = 0;
    file[n++] = 1; file[n++] = 0;           /* version 1.0 */
    file[n++] = 0;                          /* no external references */
    for (i = 0; i < 8; i++) file[n++] = 0;  /* TotalFileSize, filled in at the end */
    file[n++] = 0;                          /* authoring field "" */
    {
        uint32_t total = (uint32_t) (n - s + 4), un = total - 13;
        for (i = 0; i < 4; i++) {
            file[s + 1 + i] = (uint8_t) (total >> (8 * i));
            file[s + 5 + i] = (uint8_t) (un >> (8 * i));
        }
    }
    hdr_end = n;
    a = vkvm_adler32(1, file + s, n - s);
    for (i = 0; i < 4; i++) file[n++] = (uint8_t) (a >> (8 * i));
    /* section 1: the objects, stored as they are or in a zlib stream of stored blocks */
    s = n;
    file[n++] = (uint8_t) compress;
    n += 8;
    if (!compress) {
        memcpy(file + n, objs->buf, objs->len);
        n += objs->len;
    } else {
        size_t pos = 0;
        file[n++] = 0x78; file[n++] = 0x01;
        while (pos < objs->len) {
            size_t k = objs->len - pos < 1000 ? objs->len - pos : 1000;
            file[n++] = pos + k == objs->len ? 1 : 0;      /* BFINAL, BTYPE 00 */
            file[n++] = (uint8_t) k; file[n++] = (uint8_t) (k >> 8);
            file[n++] = (uint8_t) ~k; file[n++] = (uint8_t) (~k >> 8);
            memcpy(file + n, objs->buf + pos, k);
            n += k;
            pos += k;
        }
        a = vkvm_adler32(1, objs->buf, objs->len);
        file[n++] = (uint8_t) (a >> 24); file[n++] = (uint8_t) (a >> 16);
        file[n++] = (uint8_t) (a >> 8); file[n++] = (uint8_t) a;
    }
    {
        uint32_t total = (uint32_t) (n - s + 4), un = (uint32_t) objs->len;
        for (i = 0; i < 4; i++) {
            file[s + 1 + i] = (uint8_t) (total >> (8 * i));
            file[s + 5 + i] = (uint8_t) (un >> (8 * i));
        }
    }
    a = vkvm_adler32(1, file + s, n - s);
    for (i = 0; i < 4; i++) file[n++] = (uint8_t) (a >> (8 * i));
    for (i = 0; i < 4; i++) file[29 + i] = (uint8_t) (n >> (8 * i));
    a = vkvm_adler32(1, file + 12, hdr_end - 12);
    for (i = 0; i < 4; i++) file[hdr_end + i] = (uint8_t) (a >> (8 * i));
    return n;
}

/* ---- the test scene ----------------------------------------------------------------------- */

typedef struct {
    uint32_t cube_mesh, quad_mesh, glass_mesh, camera, light, world, image, cube_va;
} scene_ids;

/*
 * A World with a perspective camera at z = 6 looking down -Z, a directional light shining
 * along -Z (its node's default direction), a blue background, and three meshes:
 *   - a lit red cube (Material, normals), rotated 30 degrees about y, culling back faces;
 *   - a textured quad behind it covering the view (4x4 palettised RGB texture);
 *   - a half-transparent green quad on layer 1 in front of the cube's lower half.
 */
static void make_scene(writer *w, scene_ids *id) {
    static const int16_t cube[24][3] = {
        { -1, -1, 1 }, { 1, -1, 1 }, { -1, 1, 1 }, { 1, 1, 1 },        /* +z */
        { 1, -1, -1 }, { -1, -1, -1 }, { 1, 1, -1 }, { -1, 1, -1 },    /* -z */
        { 1, -1, 1 }, { 1, -1, -1 }, { 1, 1, 1 }, { 1, 1, -1 },        /* +x */
        { -1, -1, -1 }, { -1, -1, 1 }, { -1, 1, -1 }, { -1, 1, 1 },    /* -x */
        { -1, 1, 1 }, { 1, 1, 1 }, { -1, 1, -1 }, { 1, 1, -1 },        /* +y */
        { -1, -1, -1 }, { 1, -1, -1 }, { -1, -1, 1 }, { 1, -1, 1 }     /* -y */
    };
    static const int8_t normal[6][3] = {
        { 0, 0, 127 }, { 0, 0, -127 }, { 127, 0, 0 }, { -127, 0, 0 }, { 0, 127, 0 }, { 0, -127, 0 }
    };
    uint32_t va_pos, va_nrm, vb, ib, mat, pm, ap, quad_va, quad_tc, quad_vb, quad_ib, tex, qap;
    uint32_t glass_cm, glass_ap, glass_vb, glass_va, glass_ib, bg;
    int i, k;
    float cube_trs[10] = { 0, 0, 0, 1, 1, 1, 30, 0, 1, 0 };
    float cam_trs[10] = { 0, 0, 6, 1, 1, 1, 0, 0, 0, 1 };
    memset(w, 0, sizeof *w);
    w->next = 2;

    /* cube positions: 16-bit, delta-encoded to exercise that path */
    va_pos = begin(w, M3G_VERTEX_ARRAY);
    object3d(w);
    w8(w, 2); w8(w, 3); w8(w, 1); w16(w, 24);
    {
        int prev[3] = { 0, 0, 0 };
        for (i = 0; i < 24; i++) {
            for (k = 0; k < 3; k++) { w16(w, (cube[i][k] - prev[k]) & 0xFFFF); prev[k] = cube[i][k]; }
        }
    }
    end(w);
    id->cube_va = va_pos;
    va_nrm = begin(w, M3G_VERTEX_ARRAY);
    object3d(w);
    w8(w, 1); w8(w, 3); w8(w, 0); w16(w, 24);
    for (i = 0; i < 24; i++) for (k = 0; k < 3; k++) w8(w, normal[i / 4][k] & 255);
    end(w);
    vb = begin(w, M3G_VERTEX_BUFFER);
    object3d(w);
    w8(w, 255); w8(w, 255); w8(w, 255); w8(w, 255);
    w32(w, va_pos); wf(w, 0); wf(w, 0); wf(w, 0); wf(w, 1.0f);
    w32(w, va_nrm); w32(w, 0); w32(w, 0);
    end(w);
    /* six strips of four, explicit 8-bit indices */
    ib = begin(w, M3G_TRIANGLE_STRIP_ARRAY);
    object3d(w);
    w8(w, 129); w32(w, 24);
    for (i = 0; i < 24; i++) w8(w, i);
    w32(w, 6);
    for (i = 0; i < 6; i++) w32(w, 4);
    end(w);
    mat = begin(w, M3G_MATERIAL);
    object3d(w);
    w8(w, 51); w8(w, 0); w8(w, 0);                      /* ambient */
    w8(w, 230); w8(w, 0); w8(w, 0); w8(w, 255);         /* diffuse */
    w8(w, 0); w8(w, 0); w8(w, 0);                       /* emissive */
    w8(w, 0); w8(w, 0); w8(w, 0);                       /* specular */
    wf(w, 0.0f); w8(w, 0);
    end(w);
    pm = begin(w, M3G_POLYGON_MODE);
    object3d(w);
    w8(w, M3G_CULL_BACK); w8(w, M3G_SHADE_SMOOTH); w8(w, M3G_WINDING_CCW);
    w8(w, 0); w8(w, 0); w8(w, 1);
    end(w);
    ap = begin(w, M3G_APPEARANCE);
    object3d(w);
    w8(w, 0); w32(w, 0); w32(w, 0); w32(w, pm); w32(w, mat); w32(w, 0);
    end(w);
    id->cube_mesh = begin(w, M3G_MESH);
    node(w, cube_trs);
    w32(w, vb); w32(w, 1); w32(w, ib); w32(w, ap);
    end(w);

    /* the textured backdrop: z = -3, wide enough to cover the view */
    id->image = begin(w, M3G_IMAGE2D);
    object3d(w);
    w8(w, M3G_IMAGE_RGB); w8(w, 0); w32(w, 4); w32(w, 4);
    w32(w, 12);                                          /* palette: 4 RGB entries */
    w8(w, 255); w8(w, 255); w8(w, 0);                    /* 0 yellow */
    w8(w, 0); w8(w, 255); w8(w, 255);                    /* 1 cyan */
    w8(w, 255); w8(w, 0); w8(w, 255);                    /* 2 magenta */
    w8(w, 255); w8(w, 255); w8(w, 255);                  /* 3 white */
    w32(w, 16);
    for (i = 0; i < 16; i++) w8(w, (i / 4 < 2 ? 0 : 2) + (i % 4 < 2 ? 0 : 1));
    end(w);
    tex = begin(w, M3G_TEXTURE2D);
    transformable(w, NULL);
    w32(w, id->image); w8(w, 0); w8(w, 0); w8(w, 0);
    w8(w, M3G_FUNC_REPLACE); w8(w, M3G_WRAP_CLAMP); w8(w, M3G_WRAP_CLAMP);
    w8(w, 208); w8(w, 210);
    end(w);
    quad_va = begin(w, M3G_VERTEX_ARRAY);
    object3d(w);
    w8(w, 2); w8(w, 3); w8(w, 0); w16(w, 4);
    w16(w, -10 & 0xFFFF); w16(w, -10 & 0xFFFF); w16(w, -3 & 0xFFFF);
    w16(w, 10); w16(w, -10 & 0xFFFF); w16(w, -3 & 0xFFFF);
    w16(w, -10 & 0xFFFF); w16(w, 10); w16(w, -3 & 0xFFFF);
    w16(w, 10); w16(w, 10); w16(w, -3 & 0xFFFF);
    end(w);
    quad_tc = begin(w, M3G_VERTEX_ARRAY);
    object3d(w);
    w8(w, 1); w8(w, 2); w8(w, 0); w16(w, 4);
    /* (s, t) with t = 0 at the top of the image: bottom-left vertex gets t = 1 */
    w8(w, 0); w8(w, 1);  w8(w, 1); w8(w, 1);  w8(w, 0); w8(w, 0);  w8(w, 1); w8(w, 0);
    end(w);
    quad_vb = begin(w, M3G_VERTEX_BUFFER);
    object3d(w);
    w8(w, 255); w8(w, 255); w8(w, 255); w8(w, 255);
    w32(w, quad_va); wf(w, 0); wf(w, 0); wf(w, 0); wf(w, 1.0f);
    w32(w, 0); w32(w, 0);
    w32(w, 1); w32(w, quad_tc); wf(w, 0); wf(w, 0); wf(w, 0); wf(w, 1.0f);
    end(w);
    quad_ib = begin(w, M3G_TRIANGLE_STRIP_ARRAY);           /* implicit, from 0 */
    object3d(w);
    w8(w, 1); w8(w, 0); w32(w, 1); w32(w, 4);
    end(w);
    qap = begin(w, M3G_APPEARANCE);
    object3d(w);
    w8(w, 0); w32(w, 0); w32(w, 0); w32(w, 0); w32(w, 0); w32(w, 1); w32(w, tex);
    end(w);
    id->quad_mesh = begin(w, M3G_MESH);
    node(w, NULL);
    w32(w, quad_vb); w32(w, 1); w32(w, quad_ib); w32(w, qap);
    end(w);

    /* half-transparent green glass on layer 1 at z = 2, over the lower half */
    glass_va = begin(w, M3G_VERTEX_ARRAY);
    object3d(w);
    w8(w, 1); w8(w, 3); w8(w, 0); w16(w, 4);
    w8(w, -3 & 255); w8(w, -3 & 255); w8(w, 2);  w8(w, 3); w8(w, -3 & 255); w8(w, 2);
    w8(w, -3 & 255); w8(w, 0); w8(w, 2);         w8(w, 3); w8(w, 0); w8(w, 2);
    end(w);
    glass_vb = begin(w, M3G_VERTEX_BUFFER);
    object3d(w);
    w8(w, 0); w8(w, 255); w8(w, 0); w8(w, 128);             /* default colour, alpha 1/2 */
    w32(w, glass_va); wf(w, 0); wf(w, 0); wf(w, 0); wf(w, 1.0f);
    w32(w, 0); w32(w, 0); w32(w, 0);
    end(w);
    glass_ib = begin(w, M3G_TRIANGLE_STRIP_ARRAY);
    object3d(w);
    w8(w, 1); w8(w, 0); w32(w, 1); w32(w, 4);
    end(w);
    glass_cm = begin(w, M3G_COMPOSITING_MODE);
    object3d(w);
    w8(w, 1); w8(w, 1); w8(w, 1); w8(w, 1); w8(w, M3G_BLEND_ALPHA); w8(w, 0);
    wf(w, 0); wf(w, 0);
    end(w);
    glass_ap = begin(w, M3G_APPEARANCE);
    object3d(w);
    w8(w, 1); w32(w, glass_cm); w32(w, 0); w32(w, 0); w32(w, 0); w32(w, 0);
    end(w);
    id->glass_mesh = begin(w, M3G_MESH);
    node(w, NULL);
    w32(w, glass_vb); w32(w, 1); w32(w, glass_ib); w32(w, glass_ap);
    end(w);

    id->camera = begin(w, M3G_CAMERA);
    node(w, cam_trs);
    w8(w, M3G_CAMERA_PERSPECTIVE); wf(w, 60.0f); wf(w, 1.0f); wf(w, 1.0f); wf(w, 50.0f);
    end(w);
    id->light = begin(w, M3G_LIGHT);
    node(w, NULL);
    wf(w, 1); wf(w, 0); wf(w, 0);
    w8(w, 255); w8(w, 255); w8(w, 255); w8(w, M3G_LIGHT_DIRECTIONAL);
    wf(w, 1.0f); wf(w, 45.0f); wf(w, 0.0f);
    end(w);
    bg = begin(w, M3G_BACKGROUND);
    object3d(w);
    w8(w, 0); w8(w, 0); w8(w, 255); w8(w, 255);
    w32(w, 0); w8(w, 32); w8(w, 32); w32(w, 0); w32(w, 0); w32(w, 0); w32(w, 0);
    w8(w, 1); w8(w, 1);
    end(w);
    id->world = begin(w, M3G_WORLD);
    node(w, NULL);
    w32(w, 5);
    w32(w, id->quad_mesh); w32(w, id->cube_mesh); w32(w, id->glass_mesh);
    w32(w, id->camera); w32(w, id->light);
    w32(w, id->camera); w32(w, bg);
    end(w);
}

static uint8_t file_buf[1 << 17];

static int load(vkvm_m3g_file *f, const uint8_t *d, size_t n) {
    vkvm_m3d_arena a;
    vkvm_m3d_arena_init(&a, arena_mem, sizeof arena_mem);
    return vkvm_m3g_load(f, d, n, &a);
}

static int test_load(void) {
    writer w;
    scene_ids id;
    vkvm_m3g_file f;
    const vkvm_m3g_node *world, *cube;
    const vkvm_m3g_array *pos;
    const vkvm_m3g_image *img;
    size_t n;
    int compress;
    make_scene(&w, &id);
    for (compress = 0; compress < 2; compress++) {
        n = finish(&w, compress, file_buf);
        CHECK(load(&f, file_buf, n) == VKVM_M3D_OK);
        CHECK(f.count == id.world + 1);
        world = vkvm_m3g_find_world(&f);
        CHECK(world && world == f.objects[id.world]);
        CHECK(world->nchildren == 5 && world->active_camera == f.objects[id.camera]);
        cube = (const vkvm_m3g_node *) f.objects[id.cube_mesh];
        CHECK(cube->parent == world && cube->nsub == 1);
        /* delta-encoded positions decode to the original coordinates */
        pos = cube->vertices->positions;
        CHECK(pos->count == 24 && pos->components == 3);
        CHECK(pos->data[5 * 3] == -1 && pos->data[23 * 3 + 2] == 1 && pos->data[3 * 3 + 1] == 1);
        CHECK(cube->sub_strips[0]->count == 24 && cube->sub_strips[0]->nstrips == 6);
        /* component transform: rotation of 30 degrees about y */
        CHECK(fabsf(cube->local.m[0] - cosf(30.0f * 3.14159265f / 180.0f)) < 1e-5f);
        CHECK(fabsf(cube->local.m[2] - sinf(30.0f * 3.14159265f / 180.0f)) < 1e-5f);
        img = (const vkvm_m3g_image *) f.objects[id.image];
        CHECK(img->width == 4 && img->tex.texels && img->tex.log2_w == 2);
        CHECK(((const uint16_t *) img->tex.texels)[0] == VKVM_S3D_RGB565(255, 255, 0));
        CHECK(((const uint16_t *) img->tex.texels)[15] == VKVM_S3D_RGB565(255, 255, 255));
    }
    return 0;
}

static int test_errors(void) {
    writer w;
    scene_ids id;
    vkvm_m3g_file f;
    size_t n, cut, i;
    int accepted = 0;
    uint8_t *copy;
    make_scene(&w, &id);
    n = finish(&w, 0, file_buf);
    /* every cut short file is rejected; ASan sees reads past the end */
    for (cut = 0; cut < n; cut++) {
        copy = malloc(cut ? cut : 1);
        memcpy(copy, file_buf, cut);
        accepted += load(&f, copy, cut) == VKVM_M3D_OK;
        free(copy);
    }
    CHECK(accepted == 0);
    /* any flipped bit breaks the section checksum */
    for (i = 12; i < n; i += 3) {
        copy = malloc(n);
        memcpy(copy, file_buf, n);
        copy[i] ^= 0x10;
        accepted += load(&f, copy, n) == VKVM_M3D_OK;
        free(copy);
    }
    CHECK(accepted == 0);
    /* a forward reference is an error even with a good checksum: the World is made to
     * name itself as its camera */
    {
        writer w2 = w;
        size_t at = w2.len - 8;          /* activeCamera field of the last object */
        uint32_t self = id.world;
        w2.buf[at] = (uint8_t) self; w2.buf[at + 1] = 0; w2.buf[at + 2] = 0; w2.buf[at + 3] = 0;
        n = finish(&w2, 0, file_buf);
        CHECK(load(&f, file_buf, n) == VKVM_M3D_ERR_FORMAT);
    }
    /* a reference to the wrong type: the World's background names the camera */
    {
        writer w2 = w;
        size_t at = w2.len - 4;
        w2.buf[at] = (uint8_t) id.camera;
        n = finish(&w2, 0, file_buf);
        CHECK(load(&f, file_buf, n) == VKVM_M3D_ERR_FORMAT);
    }
    /* a too-small arena fails cleanly */
    {
        vkvm_m3d_arena a;
        n = finish(&w, 1, file_buf);
        vkvm_m3d_arena_init(&a, arena_mem, 2000);
        CHECK(vkvm_m3g_load(&f, file_buf, n, &a) == VKVM_M3D_ERR_NOMEM);
    }
    return 0;
}

/* ---- drawing ------------------------------------------------------------------------------ */

enum { W = 96, H = 96 };
static uint16_t color[W * H], depth[W * H];

static void save(const char *name) {
    char path[512];
    FILE *fp;
    int i;
    if (!out_dir) return;
    snprintf(path, sizeof path, "%s/%s.ppm", out_dir, name);
    fp = fopen(path, "wb");
    if (!fp) return;
    fprintf(fp, "P6\n%d %d\n255\n", W, H);
    for (i = 0; i < W * H; i++) {
        fputc((color[i] >> 11) << 3, fp);
        fputc(((color[i] >> 5) & 63) << 2, fp);
        fputc((color[i] & 31) << 3, fp);
    }
    fclose(fp);
}

static void rgb(uint16_t c, int *r, int *g, int *b) {
    *r = (c >> 11) << 3;
    *g = ((c >> 5) & 63) << 2;
    *b = (c & 31) << 3;
}

static int test_render(void) {
    writer w;
    scene_ids id;
    vkvm_m3g_file f;
    vkvm_s3d_target t = { color, depth, W, H, W };
    vkvm_s3d_state s;
    long drawn;
    int r, g, b;
    size_t n;
    make_scene(&w, &id);
    n = finish(&w, 1, file_buf);
    CHECK(load(&f, file_buf, n) == VKVM_M3D_OK);
    vkvm_s3d_state_init(&s, &t);
    drawn = vkvm_m3g_render_world(&t, &s, vkvm_m3g_find_world(&f));
    save("m3g-scene");
    CHECK(drawn > 0);

    /* The cube's front, lit by a light shining along -Z onto a face turned 30 degrees:
     * red = diffuse 0.9 * cos 30 = 0.78 (199, 192 after RGB565). The material's ambient
     * term adds nothing because the scene has no ambient light. */
    rgb(color[(H / 2 - 12) * W + W / 2], &r, &g, &b);
    CHECK(r >= 184 && r <= 208 && g < 16 && b < 16);
    /* The backdrop's texture, with t = 0 at the top: top-left texel yellow (the backdrop
     * reaches past the view, so the corner pixel is well inside the top-left quarter). */
    rgb(color[2 * W + 2], &r, &g, &b);
    CHECK(r > 200 && g > 200 && b < 40);
    rgb(color[2 * W + (W - 3)], &r, &g, &b);
    CHECK(r < 40 && g > 200 && b > 200);                /* top-right texel cyan */
    /* The glass spans the lower half of the view; half green over the texture:
     * over magenta at the lower left a grey, over white at the lower right a light green. */
    rgb(color[(H - 3) * W + 2], &r, &g, &b);
    CHECK(r > 90 && r < 170 && g > 90 && g < 170 && b > 90 && b < 170);
    rgb(color[(H - 3) * W + (W - 3)], &r, &g, &b);
    CHECK(g > 200 && r > 90 && r < 170 && b > 90 && b < 170);
    /* The cube's lower half is behind the glass too: half red, half green. */
    rgb(color[(H / 2 + 8) * W + W / 2], &r, &g, &b);
    CHECK(r > 70 && r < 130 && g > 100 && g < 150 && b < 16);
    return 0;
}

static int test_background_only(void) {
    vkvm_s3d_target t = { color, depth, W, H, W };
    vkvm_s3d_state s;
    writer w;
    scene_ids id;
    vkvm_m3g_file f;
    vkvm_m3g_node *world;
    size_t n;
    make_scene(&w, &id);
    n = finish(&w, 0, file_buf);
    CHECK(load(&f, file_buf, n) == VKVM_M3D_OK);
    world = (vkvm_m3g_node *) f.objects[id.world];
    /* hide everything but the camera: only the background colour remains */
    ((vkvm_m3g_node *) f.objects[id.quad_mesh])->rendering_enabled = 0;
    ((vkvm_m3g_node *) f.objects[id.cube_mesh])->rendering_enabled = 0;
    ((vkvm_m3g_node *) f.objects[id.glass_mesh])->rendering_enabled = 0;
    vkvm_s3d_state_init(&s, &t);
    CHECK(vkvm_m3g_render_world(&t, &s, world) == 0);
    CHECK(color[0] == VKVM_S3D_RGB565(0, 0, 255) && color[W * H - 1] == color[0]);
    world->active_camera = NULL;
    CHECK(vkvm_m3g_render_world(&t, &s, world) == -1);
    return 0;
}

int main(int argc, char **argv) {
    struct { const char *name; int (*fn)(void); } tests[] = {
        { "inflate: fixed and dynamic Huffman, corruption", test_inflate },
        { "load: plain and compressed sections, references, encodings", test_load },
        { "load: truncation, checksums, bad references, small arena", test_errors },
        { "render: lighting, texture orientation, layers and alpha", test_render },
        { "render: background, hidden nodes, no camera", test_background_only },
    };
    int i, failed = 0;
    if (argc == 3 && strcmp(argv[1], "-o") == 0) out_dir = argv[2];
    for (i = 0; i < (int) (sizeof tests / sizeof tests[0]); i++) {
        int r = tests[i].fn();
        printf("%s %s\n", r ? "FAIL" : "ok  ", tests[i].name);
        failed += r != 0;
    }
    return failed ? 1 : 0;
}
