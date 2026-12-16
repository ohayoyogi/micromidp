/*
 * Host regression tests for javacall/implementation/soft3d/micro3d.c.
 *
 * Real figures from games cannot be committed, so the tests write their own MBAC, MTRA and
 * BMP files with a small encoder here, in the layouts the loader reads, and check that every
 * field comes back. They also feed every truncation and many corruptions of those files to
 * the loaders, which must fail cleanly (run under AddressSanitizer by `make sanitize`).
 */
#include "vkvm_micro3d.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { \
    fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__, #x); \
    return 1; } } while (0)

/* ---- a little writer: bytes, and an LSB-first bit stream ---------------------------------- */

typedef struct {
    uint8_t  buf[8192];
    size_t   len;
    uint32_t acc;
    int      nacc;
} writer;

static void w8(writer *w, int v) { w->buf[w->len++] = (uint8_t) v; }
static void w16(writer *w, int v) { w8(w, v & 255); w8(w, (v >> 8) & 255); }
static void w32(writer *w, int32_t v) { w16(w, v & 0xFFFF); w16(w, (v >> 16) & 0xFFFF); }
static void wbits(writer *w, uint32_t v, int n) {
    int i;
    for (i = 0; i < n; i++) {
        w->acc |= ((v >> i) & 1u) << w->nacc;
        if (++w->nacc == 8) {
            w8(w, (int) w->acc);
            w->acc = 0;
            w->nacc = 0;
        }
    }
}
static void wflush(writer *w) { if (w->nacc) { w8(w, (int) w->acc); w->acc = 0; w->nacc = 0; } }

static uint8_t arena_mem[1 << 18];

/* ---- a version 3 figure: two bones, a textured triangle and a quad ------------------------ */

static void make_v3(writer *w) {
    static const int16_t verts[5][3] = {
        { 0, 0, 0 }, { 100, 0, 0 }, { 0, 100, 0 }, { 100, 100, 0 }, { -300, 2000, -7 }
    };
    int i, k;
    memset(w, 0, sizeof *w);
    w8(w, 'M'); w8(w, 'B'); w8(w, 3); w8(w, 0);
    w16(w, 5); w16(w, 1); w16(w, 1); w16(w, 2);     /* vertices, T3, T4, bones */
    for (i = 0; i < 5; i++) for (k = 0; k < 3; k++) w16(w, verts[i][k]);
    /* triangle: transparent (bit 1) */
    w16(w, 2); w16(w, 0); w16(w, 1); w16(w, 2);
    w8(w, 1); w8(w, 2); w8(w, 3); w8(w, 4); w8(w, 5); w8(w, 6);
    /* quad: quad marker (bit 0) and double-faced (bit 2) */
    w16(w, 5); w16(w, 0); w16(w, 1); w16(w, 2); w16(w, 3);
    for (i = 0; i < 8; i++) w8(w, 10 + i);
    /* bones: root with 4 vertices at (0, 0, 50); child with 1 vertex, rotated 90 deg about z */
    w16(w, 4); w16(w, -1);
    w16(w, 4096); w16(w, 0); w16(w, 0); w16(w, 0);
    w16(w, 0); w16(w, 4096); w16(w, 0); w16(w, 0);
    w16(w, 0); w16(w, 0); w16(w, 4096); w16(w, 50);
    w16(w, 1); w16(w, 0);
    w16(w, 0); w16(w, -4096); w16(w, 0); w16(w, 10);
    w16(w, 4096); w16(w, 0); w16(w, 0); w16(w, 0);
    w16(w, 0); w16(w, 0); w16(w, 4096); w16(w, 0);
}

static int test_v3(void) {
    writer w;
    vkvm_m3d_arena a;
    vkvm_m3d_figure f;
    float bones[2][12], xyz[5][3];
    make_v3(&w);
    vkvm_m3d_arena_init(&a, arena_mem, sizeof arena_mem);
    CHECK(vkvm_m3d_figure_load(&f, w.buf, w.len, &a) == VKVM_M3D_OK);
    CHECK((long) a.used <= vkvm_m3d_figure_bytes(w.buf, w.len));
    CHECK(f.version == 3 && f.num_vertices == 5 && f.num_bones == 2 && f.num_polys == 2);
    CHECK(f.normals == NULL && f.num_textures == 1 && f.num_patterns == 1);
    CHECK(f.vertices[4][0] == -300 && f.vertices[4][1] == 2000 && f.vertices[4][2] == -7);
    CHECK(f.polys[0].nverts == 3 && f.polys[1].nverts == 4);
    CHECK(f.polys[0].flags == (VKVM_M3D_POLY_TEXTURED | VKVM_M3D_POLY_TRANSPARENT));
    CHECK(f.polys[1].flags == (VKVM_M3D_POLY_TEXTURED | VKVM_M3D_POLY_DOUBLE_FACE));
    CHECK(f.polys[0].uv[2][0] == 5 && f.polys[0].uv[2][1] == 6);
    CHECK(f.polys[1].v[3] == 3 && f.polys[1].uv[3][1] == 17);
    CHECK(f.bones[1].parent == 0 && f.bones[1].m[3] == 10.0f && f.bones[0].m[11] == 50.0f);

    /* World = parent * bone: vertex 4 rotated 90 deg about z, moved by (10, 0, 0) + (0, 0, 50). */
    vkvm_m3d_pose(&f, NULL, 0, 0, bones);
    vkvm_m3d_skin(&f, (const float (*)[12]) bones, xyz, NULL);
    CHECK(xyz[1][0] == 100 && xyz[1][2] == 50);
    CHECK(fabsf(xyz[4][0] - (-2000 + 10)) < 1e-3f);
    CHECK(fabsf(xyz[4][1] - (-300)) < 1e-3f);
    CHECK(fabsf(xyz[4][2] - (-7 + 50)) < 1e-3f);
    return 0;
}

/* ---- a version 5 figure: packed vertices and normals, C and T polygons, patterns ---------- */

static void make_v5(writer *w) {
    int i;
    memset(w, 0, sizeof *w);
    w8(w, 'M'); w8(w, 'B'); w8(w, 5); w8(w, 0);
    w8(w, 2); w8(w, 2); w8(w, 3); w8(w, 1);         /* vertex, normal, polygon, bone formats */
    w16(w, 6); w16(w, 1); w16(w, 1); w16(w, 1);     /* vertices, T3, T4, bones */
    w16(w, 1); w16(w, 1);                           /* C3, C4 */
    w16(w, 2); w16(w, 2); w16(w, 2);                /* textures, patterns, colours */
    /* pattern table: pattern 0 = C3, T3 on texture 1; pattern 1 = C4, T4 on texture 0 */
    w16(w, 1); w16(w, 0);  w16(w, 0); w16(w, 0);  w16(w, 1); w16(w, 0);
    w16(w, 0); w16(w, 1);  w16(w, 0); w16(w, 1);  w16(w, 0); w16(w, 0);
    /* vertices: a block of 2 at 8 bits, a block of 4 at 13 bits */
    wbits(w, (0u << 6) | 1u, 8);
    wbits(w, (uint32_t) -5 & 0xFF, 8); wbits(w, 7, 8); wbits(w, (uint32_t) -128 & 0xFF, 8);
    wbits(w, 127, 8); wbits(w, 0, 8); wbits(w, 1, 8);
    wbits(w, (2u << 6) | 3u, 8);
    for (i = 0; i < 4; i++) {
        wbits(w, (uint32_t) (-4000 + i) & 0x1FFF, 13);
        wbits(w, (uint32_t) (4000 - i) & 0x1FFF, 13);
        wbits(w, (uint32_t) i, 13);
    }
    wflush(w);
    /* normals: +y by axis code 1, then x = 0, y = 0, negative z; then four more axis codes */
    wbits(w, 64, 7); wbits(w, 1, 3);
    wbits(w, 0, 7); wbits(w, 0, 7); wbits(w, 1, 1);
    for (i = 0; i < 4; i++) { wbits(w, 64, 7); wbits(w, (uint32_t) i, 3); }
    wflush(w);
    /* C polygons: header bytes, two colours, a triangle and a quad */
    w8(w, 6); w8(w, 3); w8(w, 8); w8(w, 1); w8(w, 0);
    wbits(w, 255, 8); wbits(w, 0, 8); wbits(w, 0, 8);
    wbits(w, 0, 8); wbits(w, 128, 8); wbits(w, 255, 8);
    wbits(w, 0x10, 6); wbits(w, 0, 3); wbits(w, 1, 3); wbits(w, 2, 3); wbits(w, 1, 1);
    wbits(w, 0x02, 6); wbits(w, 2, 3); wbits(w, 3, 3); wbits(w, 4, 3); wbits(w, 5, 3);
    wbits(w, 0, 1);
    /* T polygons, continuing the bit stream: 7-bit attributes, 3-bit indices, 8-bit UV */
    wbits(w, 7, 8); wbits(w, 3, 8); wbits(w, 8, 8); wbits(w, 0, 8);
    wbits(w, 0x21, 7); wbits(w, 0, 3); wbits(w, 1, 3); wbits(w, 2, 3);
    for (i = 0; i < 6; i++) wbits(w, (uint32_t) (200 + i), 8);
    wbits(w, 0x46, 7); wbits(w, 2, 3); wbits(w, 3, 3); wbits(w, 4, 3); wbits(w, 5, 3);
    for (i = 0; i < 8; i++) wbits(w, (uint32_t) i, 8);
    wflush(w);
    /* one bone, identity, owning all six vertices */
    w16(w, 6); w16(w, -1);
    w16(w, 4096); w16(w, 0); w16(w, 0); w16(w, 0);
    w16(w, 0); w16(w, 4096); w16(w, 0); w16(w, 0);
    w16(w, 0); w16(w, 0); w16(w, 4096); w16(w, 0);
    for (i = 0; i < 20; i++) w8(w, 0x5A);           /* trailer, not interpreted */
}

static int test_v5(void) {
    writer w;
    vkvm_m3d_arena a;
    vkvm_m3d_figure f;
    const vkvm_m3d_poly *p;
    make_v5(&w);
    vkvm_m3d_arena_init(&a, arena_mem, sizeof arena_mem);
    CHECK(vkvm_m3d_figure_load(&f, w.buf, w.len, &a) == VKVM_M3D_OK);
    CHECK((long) a.used <= vkvm_m3d_figure_bytes(w.buf, w.len));
    CHECK(f.version == 5 && f.num_vertices == 6 && f.num_polys == 4);
    CHECK(f.num_textures == 2 && f.num_patterns == 2);
    CHECK(f.vertices[0][0] == -5 && f.vertices[0][1] == 7 && f.vertices[0][2] == -128);
    CHECK(f.vertices[1][0] == 127 && f.vertices[1][2] == 1);
    CHECK(f.vertices[5][0] == -3997 && f.vertices[5][1] == 3997 && f.vertices[5][2] == 3);
    CHECK(f.normals[0][0] == 0 && f.normals[0][1] == 4096 && f.normals[0][2] == 0);
    CHECK(f.normals[1][0] == 0 && f.normals[1][1] == 0 && f.normals[1][2] == -4096);
    CHECK(f.normals[2][0] == 4096 && f.normals[4][2] == 4096 && f.normals[5][0] == -4096);

    p = &f.polys[0];    /* C triangle: attribute 0x10, one place up, is lighting */
    CHECK(!(p->flags & VKVM_M3D_POLY_TEXTURED) && p->nverts == 3);
    CHECK(p->flags == VKVM_M3D_POLY_LIGHTING);
    CHECK(p->rgb[0] == 0 && p->rgb[1] == 128 && p->rgb[2] == 255);
    CHECK(p->pattern == 0);
    p = &f.polys[1];    /* C quad */
    CHECK(p->nverts == 4 && p->v[3] == 5 && p->flags == VKVM_M3D_POLY_BLEND_ADD);
    CHECK(p->rgb[0] == 255 && p->pattern == 2u);
    p = &f.polys[2];    /* T triangle: transparent + lighting, texture 1, pattern 0 */
    CHECK(p->flags == (VKVM_M3D_POLY_TEXTURED | VKVM_M3D_POLY_TRANSPARENT
                       | VKVM_M3D_POLY_LIGHTING));
    CHECK(p->texture == 1 && p->pattern == 0 && p->uv[2][1] == 205);
    p = &f.polys[3];    /* T quad: subtractive blend + specular, texture 0, pattern 1 */
    CHECK(p->flags == (VKVM_M3D_POLY_TEXTURED | VKVM_M3D_POLY_BLEND_SUB
                       | VKVM_M3D_POLY_SPECULAR));
    CHECK(p->texture == 0 && p->pattern == 2u && p->uv[3][1] == 7);
    return 0;
}

/* ---- action tables ------------------------------------------------------------------------ */

static void make_mtra(writer *w) {
    int i;
    memset(w, 0, sizeof *w);
    w8(w, 'M'); w8(w, 'T'); w8(w, 5); w8(w, 0);
    w16(w, 1); w16(w, 7);                           /* actions, bones */
    for (i = 0; i < 8; i++) w16(w, 1);             /* per-type counts: not used */
    w32(w, 0);
    w16(w, 10);                                     /* keyframes */
    /* bone 0: type 0, a matrix with translation (1, 2, 3) */
    w8(w, 0);
    w16(w, 4096); w16(w, 0); w16(w, 0); w16(w, 1);
    w16(w, 0); w16(w, 4096); w16(w, 0); w16(w, 2);
    w16(w, 0); w16(w, 0); w16(w, 4096); w16(w, 3);
    /* bone 1: identity */
    w8(w, 1);
    /* bone 2: type 2: translate 0->(100,0,0) over frames 0..10, scale 2, rotate to +x, no roll */
    w8(w, 2);
    w16(w, 2); w16(w, 0); w16(w, 0); w16(w, 0); w16(w, 0);
               w16(w, 10); w16(w, 100); w16(w, 0); w16(w, 0);
    w16(w, 1); w16(w, 0); w16(w, 8192); w16(w, 8192); w16(w, 8192);
    w16(w, 1); w16(w, 0); w16(w, 4096); w16(w, 0); w16(w, 0);
    w16(w, 1); w16(w, 0); w16(w, 0);
    /* bone 3: type 3: translation (5, 6, 7), rotate track to +z, fixed roll a quarter turn */
    w8(w, 3);
    w16(w, 5); w16(w, 6); w16(w, 7);
    w16(w, 1); w16(w, 0); w16(w, 0); w16(w, 0); w16(w, 4096);
    w16(w, 1024);
    /* bone 4: type 4: rotate to -z, roll 0 */
    w8(w, 4);
    w16(w, 1); w16(w, 0); w16(w, 0); w16(w, 0); w16(w, -4096);
    w16(w, 1); w16(w, 0); w16(w, 0);
    /* bone 5: type 5: rotate to +y */
    w8(w, 5);
    w16(w, 1); w16(w, 0); w16(w, 0); w16(w, 4096); w16(w, 0);
    /* bone 6: type 6: translate, rotate, roll */
    w8(w, 6);
    w16(w, 1); w16(w, 0); w16(w, 9); w16(w, 9); w16(w, 9);
    w16(w, 1); w16(w, 0); w16(w, 0); w16(w, 0); w16(w, 4096);
    w16(w, 2); w16(w, 0); w16(w, 0); w16(w, 10); w16(w, 2048);
    /* pattern changes */
    w16(w, 2); w16(w, 0); w32(w, 2); w16(w, 5); w32(w, 4);
    for (i = 0; i < 20; i++) w8(w, 0);
}

/* A figure of 7 independent root bones, one vertex each at (0, 0, 10). */
static void make_star(writer *w) {
    int i;
    memset(w, 0, sizeof *w);
    w8(w, 'M'); w8(w, 'B'); w8(w, 3); w8(w, 0);
    w16(w, 7); w16(w, 0); w16(w, 0); w16(w, 7);
    for (i = 0; i < 7; i++) { w16(w, 0); w16(w, 0); w16(w, 10); }   /* each at (0, 0, 10) */
    for (i = 0; i < 7; i++) {
        w16(w, 1); w16(w, -1);
        w16(w, 4096); w16(w, 0); w16(w, 0); w16(w, 0);
        w16(w, 0); w16(w, 4096); w16(w, 0); w16(w, 0);
        w16(w, 0); w16(w, 0); w16(w, 4096); w16(w, 0);
    }
}

static int near3(const float *v, float x, float y, float z) {
    return fabsf(v[0] - x) < 1e-2f && fabsf(v[1] - y) < 1e-2f && fabsf(v[2] - z) < 1e-2f;
}

static int test_actions(void) {
    writer wm, wf;
    vkvm_m3d_arena a, count;
    vkvm_m3d_actions act;
    vkvm_m3d_figure f;
    float bones[7][12], xyz[7][3];
    make_mtra(&wm);
    make_star(&wf);
    vkvm_m3d_arena_init(&count, NULL, 0);
    CHECK(vkvm_m3d_actions_load(&act, wm.buf, wm.len, &count) == VKVM_M3D_OK);
    vkvm_m3d_arena_init(&a, arena_mem, sizeof arena_mem);
    CHECK(vkvm_m3d_actions_load(&act, wm.buf, wm.len, &a) == VKVM_M3D_OK);
    CHECK(a.used == count.used);
    CHECK(act.num_actions == 1 && act.num_bones == 7 && act.actions[0].keyframes == 10);
    CHECK(act.actions[0].num_dynamic == 2);
    CHECK(vkvm_m3d_figure_load(&f, wf.buf, wf.len, &a) == VKVM_M3D_OK);

    /* Frame 5: halfway along bone 2's translation. */
    vkvm_m3d_pose(&f, &act, 0, 5 << 16, bones);
    vkvm_m3d_skin(&f, (const float (*)[12]) bones, xyz, NULL);
    CHECK(near3(xyz[0], 1, 2, 13));          /* matrix: + (1, 2, 3) */
    CHECK(near3(xyz[1], 0, 0, 10));          /* identity */
    /* z aimed at +x, scaled by 2: (0, 0, 10) -> (20, 0, 0); plus translation (50, 0, 0) */
    CHECK(near3(xyz[2], 70, 0, 0));
    CHECK(near3(xyz[3], 5, 6, 17));          /* z stays z; roll does not move the z axis */
    CHECK(near3(xyz[4], 0, 0, -10));         /* aimed at -z: a half turn */
    CHECK(near3(xyz[5], 0, 10, 0));          /* aimed at +y */
    CHECK(near3(xyz[6], 9, 9, 19));
    /* Roll: m = m * Rz, so a positive quarter turn of bone 3 maps its x axis to +y. */
    CHECK(fabsf(bones[3][0]) < 1e-4f && fabsf(bones[3][4] - 1.0f) < 1e-4f);
    /* Interpolated roll of bone 6 at frame 5: 1024 units, so x -> +y as well. */
    CHECK(fabsf(bones[6][4] - 1.0f) < 1e-3f);

    CHECK(vkvm_m3d_action_pattern(&act, 0, 0) == 2u);
    CHECK(vkvm_m3d_action_pattern(&act, 0, 4 << 16) == 2u);
    CHECK(vkvm_m3d_action_pattern(&act, 0, 5 << 16) == 4u);
    CHECK(vkvm_m3d_action_pattern(&act, 1, 0) == 0u);

    /* Before the first key and after the last, tracks hold their ends. */
    vkvm_m3d_pose(&f, &act, 0, 40 << 16, bones);
    vkvm_m3d_skin(&f, (const float (*)[12]) bones, xyz, NULL);
    CHECK(near3(xyz[2], 120, 0, 0));
    return 0;
}

/* ---- BMP ---------------------------------------------------------------------------------- */

static void make_bmp(writer *w, int core, int top_down, int width, int height) {
    int x, y, row = (width + 3) & ~3, hdr = core ? 12 : 40, entry = core ? 3 : 4;
    int pal = 256 * entry, raster = 14 + hdr + pal;
    memset(w, 0, sizeof *w);
    w8(w, 'B'); w8(w, 'M'); w32(w, raster + row * height); w32(w, 0); w32(w, raster);
    w32(w, hdr);
    if (core) {
        w16(w, width); w16(w, height); w16(w, 1); w16(w, 8);
    } else {
        w32(w, width); w32(w, top_down ? -height : height); w16(w, 1); w16(w, 8);
        w32(w, 0); w32(w, row * height); w32(w, 2835); w32(w, 2835); w32(w, 0); w32(w, 0);
    }
    for (x = 0; x < 256; x++) {
        w8(w, x); w8(w, 255 - x); w8(w, x / 2);     /* B, G, R */
        if (!core) w8(w, 0);
    }
    for (y = 0; y < height; y++) {
        for (x = 0; x < row; x++) {
            int img_y = top_down ? y : height - 1 - y;  /* file row -> image row */
            w8(w, x < width ? (img_y * 16 + x) & 255 : 0xEE);
        }
    }
}

static int test_bmp(void) {
    int core, top;
    for (core = 0; core < 2; core++) {
        for (top = 0; top < 2 - core; top++) {
            writer w;
            vkvm_m3d_arena a;
            vkvm_s3d_texture t;
            const uint8_t *tx;
            make_bmp(&w, core, top, 4, 8);
            vkvm_m3d_arena_init(&a, arena_mem, sizeof arena_mem);
            CHECK(vkvm_m3d_bmp_load(&t, w.buf, w.len, &a) == VKVM_M3D_OK);
            CHECK(t.format == VKVM_S3D_TEX_INDEX8 && t.log2_w == 2 && t.log2_h == 3);
            tx = (const uint8_t *) t.texels;
            CHECK(tx[0] == 0 && tx[3] == 3 && tx[1 * 4 + 2] == 18 && tx[7 * 4 + 1] == 113);
            CHECK(t.palette[10] == VKVM_S3D_RGB565(5, 245, 10));
        }
    }
    {
        writer w;
        vkvm_m3d_arena a;
        vkvm_s3d_texture t;
        make_bmp(&w, 0, 0, 6, 8);   /* not a power of two */
        vkvm_m3d_arena_init(&a, arena_mem, sizeof arena_mem);
        CHECK(vkvm_m3d_bmp_load(&t, w.buf, w.len, &a) == VKVM_M3D_ERR_UNSUPPORTED);
    }
    return 0;
}

/* ---- robustness: truncation and corruption never read or write out of bounds -------------- */

static int load_any(const uint8_t *d, size_t n) {
    vkvm_m3d_arena a, count;
    vkvm_m3d_figure f;
    vkvm_m3d_actions act;
    vkvm_s3d_texture t;
    vkvm_m3d_arena_init(&a, arena_mem, sizeof arena_mem);
    vkvm_m3d_arena_init(&count, NULL, 0);
    (void) vkvm_m3d_figure_bytes(d, n);
    (void) vkvm_m3d_figure_load(&f, d, n, &a);
    (void) vkvm_m3d_actions_load(&act, d, n, &count);
    (void) vkvm_m3d_actions_load(&act, d, n, &a);
    return vkvm_m3d_bmp_load(&t, d, n, &a);
}

static int test_robustness(void) {
    writer src[4];
    int s, failures = 0;
    unsigned seed = 1;
    make_v3(&src[0]);
    make_v5(&src[1]);
    make_mtra(&src[2]);
    make_bmp(&src[3], 0, 0, 8, 8);
    for (s = 0; s < 4; s++) {
        size_t n, i;
        /* Every proper prefix must be rejected. */
        for (n = 0; n < src[s].len - (s == 1 || s == 2 ? 20 : 0); n++) {
            vkvm_m3d_arena a;
            vkvm_m3d_figure f;
            vkvm_m3d_actions act;
            vkvm_s3d_texture t;
            int e;
            uint8_t *copy = malloc(n ? n : 1);     /* exact size: ASan catches overreads */
            memcpy(copy, src[s].buf, n);
            vkvm_m3d_arena_init(&a, arena_mem, sizeof arena_mem);
            e = s < 2 ? vkvm_m3d_figure_load(&f, copy, n, &a)
              : s == 2 ? vkvm_m3d_actions_load(&act, copy, n, &a)
              : vkvm_m3d_bmp_load(&t, copy, n, &a);
            failures += e == VKVM_M3D_OK;
            free(copy);
        }
        /* Random corruption must not crash any loader, whatever it returns. */
        for (i = 0; i < 3000; i++) {
            uint8_t *copy = malloc(src[s].len);
            int flips = 1 + (int) (i % 4), k;
            memcpy(copy, src[s].buf, src[s].len);
            for (k = 0; k < flips; k++) {
                seed = seed * 1103515245u + 12345u;
                copy[4 + (seed >> 8) % (src[s].len - 4)] ^= (uint8_t) (1u << ((seed >> 4) & 7));
            }
            load_any(copy, src[s].len);
            free(copy);
        }
    }
    printf("  truncated inputs accepted: %d\n", failures);
    CHECK(failures == 0);
    return 0;
}

/* ---- drawing ------------------------------------------------------------------------------ */

/* A closed cube of six C quads, wound as figures store them (see vkvm_m3d_draw). */
static void make_cube(writer *w, unsigned material, int normals) {
    static const int16_t v[8][3] = {
        { -50, -50, -50 }, { 50, -50, -50 }, { -50, 50, -50 }, { 50, 50, -50 },
        { -50, -50, 50 },  { 50, -50, 50 },  { -50, 50, 50 },  { 50, 50, 50 }
    };
    /*
     * Strips a, b, c, d (triangles a b c and c b d), clockwise seen from outside with y
     * up -- counter-clockwise once y points down, as the engine's screen does.
     */
    static const int q[6][4] = {
        { 4, 6, 5, 7 }, { 1, 3, 0, 2 }, { 5, 7, 1, 3 }, { 0, 2, 4, 6 },
        { 6, 2, 7, 3 }, { 0, 4, 1, 5 }
    };
    int i, k;
    memset(w, 0, sizeof *w);
    w8(w, 'M'); w8(w, 'B'); w8(w, 5); w8(w, 0);
    w8(w, 1); w8(w, normals ? 1 : 0); w8(w, 3); w8(w, 1);
    w16(w, 8); w16(w, 0); w16(w, 0); w16(w, 1);
    w16(w, 0); w16(w, 6); w16(w, 1); w16(w, 1); w16(w, 1);
    w16(w, 0); w16(w, 6); w16(w, 0); w16(w, 0);
    for (i = 0; i < 8; i++) for (k = 0; k < 3; k++) w16(w, v[i][k]);
    if (normals) for (i = 0; i < 8; i++) {
        w16(w, 0); w16(w, 0); w16(w, 4096);
    }
    w8(w, 5); w8(w, 3); w8(w, 8); w8(w, 1); w8(w, 0);
    wbits(w, 200, 8); wbits(w, 100, 8); wbits(w, 50, 8);
    for (i = 0; i < 6; i++) {
        wbits(w, material >> 1, 5);
        for (k = 0; k < 4; k++) wbits(w, (uint32_t) q[i][k], 3);
        wbits(w, 0, 1);
    }
    wflush(w);
    w16(w, 8); w16(w, -1);
    w16(w, 4096); w16(w, 0); w16(w, 0); w16(w, 0);
    w16(w, 0); w16(w, 4096); w16(w, 0); w16(w, 0);
    w16(w, 0); w16(w, 0); w16(w, 4096); w16(w, 0);
}

static int test_draw(void) {
    enum { W = 64, H = 64 };
    static uint16_t color[W * H], depth[W * H];
    vkvm_s3d_target t = { color, depth, W, H, W };
    writer w;
    vkvm_m3d_arena a;
    vkvm_m3d_figure f;
    vkvm_s3d_state s;
    vkvm_s3d_mat4 m, tmp;
    vkvm_m3d_render r;
    float bones[1][12], xyz[8][3];
    long culled, all;
    make_cube(&w, 0, 0);
    vkvm_m3d_arena_init(&a, arena_mem, sizeof arena_mem);
    CHECK(vkvm_m3d_figure_load(&f, w.buf, w.len, &a) == VKVM_M3D_OK);
    vkvm_m3d_pose(&f, NULL, 0, 0, bones);
    vkvm_m3d_skin(&f, (const float (*)[12]) bones, xyz, NULL);

    vkvm_s3d_rotate(&m, 0.5f, 0, 1, 0);
    vkvm_s3d_rotate(&tmp, 0.4f, 1, 0, 0);
    vkvm_s3d_mul(&m, &tmp, &m);
    vkvm_s3d_translate(&tmp, 0, 0, -300);
    vkvm_s3d_mul(&m, &tmp, &m);
    vkvm_s3d_perspective(&tmp, 1.0f, 1.0f, 10, 1000);
    vkvm_s3d_mul(&m, &tmp, &m);
    memset(&r, 0, sizeof r);
    r.mvp = &m;
    r.pattern = ~0u;
    r.depth = 1;
    vkvm_s3d_state_init(&s, &t);

    vkvm_s3d_clear(&t, 0, 0xFFFF);
    r.cull = 1;
    culled = vkvm_m3d_draw(&t, &s, &f, (const float (*)[3]) xyz, NULL, &r);
    vkvm_s3d_clear(&t, 0, 0xFFFF);
    r.cull = 0;
    all = vkvm_m3d_draw(&t, &s, &f, (const float (*)[3]) xyz, NULL, &r);
    printf("  cube: %ld pixels with culling, %ld without\n", culled, all);
    /* A convex closed solid: culling keeps exactly the visible faces, so the silhouette is
     * the same and fewer pixels are written than when back faces are drawn too. */
    CHECK(culled > 300 && culled < all);
    CHECK(color[(H / 2) * W + W / 2] == VKVM_S3D_RGB565(200, 100, 50));
    return 0;
}

/* Exercise inherited and explicit overrides on loaded MBAC, including context gates. */
static int test_material_override(void) {
    enum { W = 64, H = 64, MID = (H / 2) * W + W / 2 };
    static uint16_t colors[W * H], depth[W * H];
    vkvm_s3d_target t = { colors, depth, W, H, W };
    vkvm_m3d_figure f;
    vkvm_m3d_arena a;
    vkvm_s3d_state s;
    vkvm_s3d_mat4 m;
    vkvm_m3d_render r;
    float bones[1][12], xyz[8][3], nrm[8][3];
    const float (*v)[3] = (const float (*)[3]) xyz;
    const float (*n)[3] = (const float (*)[3]) nrm;
    writer w;
    uint16_t src = VKVM_S3D_RGB565(200, 100, 50);
    uint16_t dst = VKVM_S3D_RGB565(0, 100, 50);
    uint16_t lit = VKVM_S3D_RGB565(100, 50, 25);
    uint16_t half = VKVM_S3D_RGB565(96, 100, 48);
    uint16_t add = VKVM_S3D_RGB565(200, 200, 96);
    make_cube(&w, VKVM_M3D_POLY_LIGHTING | VKVM_M3D_POLY_BLEND_HALF, 1);
    vkvm_m3d_arena_init(&a, arena_mem, sizeof arena_mem);
    CHECK(vkvm_m3d_figure_load(&f, w.buf, w.len, &a) == VKVM_M3D_OK);
    vkvm_m3d_pose(&f, NULL, 0, 0, bones);
    vkvm_m3d_skin(&f, (const float (*)[12]) bones, xyz, nrm);
    vkvm_s3d_ortho(&m, -100, 100, -100, 100, -100, 100);
    vkvm_s3d_state_init(&s, &t);
    memset(&r, 0, sizeof r);
    r.mvp = &m;
    r.depth = r.cull = 1;
    r.ambient = 0.5f;
#define DRAW_EXPECT(pixel) do { \
        vkvm_s3d_clear(&t, dst, 0xffff); \
        CHECK(vkvm_m3d_draw(&t, &s, &f, v, n, &r) > 0); \
        CHECK(colors[MID] == (pixel)); \
    } while (0)
    DRAW_EXPECT(src);
    r.lighting = 1;
    DRAW_EXPECT(lit);
    r.lighting_override = -1;
    r.semi_transparent = 1;
    DRAW_EXPECT(half);
    r.blend_override = 1; /* Explicit NORMAL also overrides the asset. */
    DRAW_EXPECT(src);
    r.blend_override = 3; /* ADD */
    DRAW_EXPECT(add);
    r.semi_transparent = 0;
    DRAW_EXPECT(src);

    /* Explicit ON applies to a face that did not ask for lighting in the asset. */
    make_cube(&w, 0, 1);
    vkvm_m3d_arena_init(&a, arena_mem, sizeof arena_mem);
    CHECK(vkvm_m3d_figure_load(&f, w.buf, w.len, &a) == VKVM_M3D_OK);
    r.lighting_override = 0;
    DRAW_EXPECT(src);
    r.lighting_override = 1;
    DRAW_EXPECT(lit);
    r.lighting = 0;
    DRAW_EXPECT(src);
#undef DRAW_EXPECT
    return 0;
}

int main(void) {
    struct { const char *name; int (*fn)(void); } tests[] = {
        { "MBAC version 3", test_v3 },
        { "MBAC version 5: packed data, C and T polygons, patterns", test_v5 },
        { "MTRA: every bone action type, interpolation, patterns", test_actions },
        { "BMP: info and core headers, both row orders", test_bmp },
        { "truncation and corruption", test_robustness },
        { "drawing: winding and culling", test_draw },
        { "drawing: MBAC material defaults and per-Figure overrides", test_material_override },
    };
    int i, failed = 0;
    for (i = 0; i < (int) (sizeof tests / sizeof tests[0]); i++) {
        int r = tests[i].fn();
        printf("%s %s\n", r ? "FAIL" : "ok  ", tests[i].name);
        failed += r != 0;
    }
    return failed ? 1 : 0;
}
