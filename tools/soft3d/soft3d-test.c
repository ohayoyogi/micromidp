/*
 * Host regression tests for javacall/implementation/soft3d.
 *
 * Every check here is numeric: coverage counted against a reference, pixels compared with
 * values computed independently of the rasteriser. Nothing depends on looking at a
 * picture. Pass -o DIR to also write the scenes as PPM files for a person to look at.
 */
#include "vkvm_soft3d.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define W 64
#define H 48
#define GUARD 64    /* pixels of canary on each side of the buffers */
#define CANARY 0xA5A5u

#define CHECK(x) do { if (!(x)) { \
    fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__, #x); \
    return 1; } } while (0)

static uint16_t color_mem[GUARD + W * H + GUARD];
static uint16_t depth_mem[GUARD + W * H + GUARD];
static uint16_t *color = color_mem + GUARD;
static uint16_t *depth = depth_mem + GUARD;
static vkvm_s3d_target target = { color_mem + GUARD, depth_mem + GUARD, W, H, W };
static const char *out_dir;

static void reset(void) {
    int i;
    for (i = 0; i < GUARD; i++) {
        color_mem[i] = color_mem[GUARD + W * H + i] = CANARY;
        depth_mem[i] = depth_mem[GUARD + W * H + i] = CANARY;
    }
    vkvm_s3d_clear(&target, 0, 0xFFFF);
}

static int canaries_intact(void) {
    int i;
    for (i = 0; i < GUARD; i++) {
        if (color_mem[i] != CANARY || color_mem[GUARD + W * H + i] != CANARY) return 0;
        if (depth_mem[i] != CANARY || depth_mem[GUARD + W * H + i] != CANARY) return 0;
    }
    return 1;
}

static void save(const char *name) {
    char path[512];
    FILE *f;
    int i;
    if (!out_dir) return;
    snprintf(path, sizeof path, "%s/%s.ppm", out_dir, name);
    f = fopen(path, "wb");
    if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", W, H);
    for (i = 0; i < W * H; i++) {
        uint16_t c = color[i];
        fputc((c >> 11) << 3, f);
        fputc(((c >> 5) & 63) << 2, f);
        fputc((c & 31) << 3, f);
    }
    fclose(f);
}

/* A vertex given directly in pixels, through an identity "projection" at w = 1. */
static vkvm_s3d_vertex px(float sx, float sy, float z) {
    vkvm_s3d_vertex v;
    memset(&v, 0, sizeof v);
    v.x = sx / W * 2.0f - 1.0f;
    v.y = 1.0f - sy / H * 2.0f;
    v.z = z;
    v.w = 1.0f;
    v.r = v.g = v.b = 255;
    return v;
}

static void flat_state(vkvm_s3d_state *s) {
    vkvm_s3d_state_init(s, &target);
    s->flags = 0;
    s->cull = VKVM_S3D_CULL_NONE;
}

/* ---- coverage --------------------------------------------------------------------------- */

static unsigned rng = 12345;
static float frand(float lo, float hi) {
    rng = rng * 1103515245u + 12345u;
    return lo + (hi - lo) * (float) ((rng >> 8) & 0xFFFF) / 65535.0f;
}

/*
 * Reference coverage, written independently: a pixel centre is inside when every edge
 * function is positive, or zero on a top or left edge. Exact ties are rare with random
 * float vertices, and the comparison tolerates none.
 */
static int ref_inside(float x0, float y0, float x1, float y1, float x2, float y2,
                      float px_, float py_) {
    float area = (x1 - x0) * (y2 - y0) - (x2 - x0) * (y1 - y0);
    float e[3];
    float ax[3] = { x0, x1, x2 }, ay[3] = { y0, y1, y2 };
    int i;
    if (area == 0.0f) return 0;
    for (i = 0; i < 3; i++) {
        int j = (i + 1) % 3;
        float dx = ax[j] - ax[i], dy = ay[j] - ay[i];
        float f = dx * (py_ - ay[i]) - dy * (px_ - ax[i]);
        if (area < 0) f = -f;
        e[i] = f;
        if (f < 0) return 0;
        if (f == 0) {
            /* In screen space (y down) with this orientation, a top edge is horizontal
             * and runs right-to-left... normalise by orientation instead: */
            float ddx = area < 0 ? -dx : dx, ddy = area < 0 ? -dy : dy;
            int top = ddy == 0 && ddx < 0;
            int left = ddy > 0;
            if (!(top || left)) return 0;
        }
    }
    (void) e;
    return 1;
}

static int test_coverage_matches_reference(void) {
    vkvm_s3d_state s;
    int trial, mismatches = 0;
    long covered = 0;
    flat_state(&s);
    for (trial = 0; trial < 300; trial++) {
        float x[3], y[3];
        vkvm_s3d_vertex v[3];
        int i, yy, xx;
        reset();
        for (i = 0; i < 3; i++) {
            x[i] = frand(-8, W + 8);
            y[i] = frand(-8, H + 8);
            v[i] = px(x[i], y[i], 0);
        }
        vkvm_s3d_triangle(&target, &s, &v[0], &v[1], &v[2]);
        for (yy = 0; yy < H; yy++) {
            for (xx = 0; xx < W; xx++) {
                int got = color[yy * W + xx] != 0;
                int want = ref_inside(x[0], y[0], x[1], y[1], x[2], y[2],
                                      xx + 0.5f, yy + 0.5f);
                mismatches += got != want;
                covered += want;
            }
        }
    }
    /*
     * The rasteriser goes through NDC and back, so a centre within float rounding of an
     * edge can land on either side. Allow that and nothing more: well under 0.01% of the
     * 921,600 pixels tested.
     */
    printf("  coverage: %d mismatches in %d pixels (%ld inside)\n",
           mismatches, 300 * W * H, covered);
    CHECK(covered > 300L * W * H / 10);   /* the triangles are not degenerate */
    CHECK(mismatches <= 30);
    CHECK(canaries_intact());
    return 0;
}

/* Triangles sharing edges, drawn additively: every pixel is covered exactly once. */
static int test_shared_edges_no_gap_no_overlap(void) {
    vkvm_s3d_state s;
    int trial;
    flat_state(&s);
    s.blend = VKVM_S3D_BLEND_ADD;
    for (trial = 0; trial < 200; trial++) {
        /* A fan around a random interior point, covering a random convex-ish polygon. */
        vkvm_s3d_vertex c, ring[7];
        int i, n = 7, yy, xx;
        float cx = frand(16, W - 16), cy = frand(12, H - 12);
        reset();
        c = px(cx, cy, 0);
        c.r = c.g = c.b = 8; /* one 565 blue step: (8 >> 3) = 1 */
        for (i = 0; i < n; i++) {
            float a = 6.2831853f * (i + frand(0.1f, 0.9f)) / n;
            float rad = frand(10, 40);
            ring[i] = px(cx + rad * cosf(a), cy + rad * sinf(a), 0);
            ring[i].r = ring[i].g = ring[i].b = 8;
        }
        {
            long drawn = 0;
            int lit = 0;
            for (i = 0; i < n; i++) {
                drawn += vkvm_s3d_triangle(&target, &s, &c, &ring[i], &ring[(i + 1) % n]);
            }
            for (i = 0; i < W * H; i++) lit += color[i] != 0;
            /* Each drawn pixel lit exactly one pixel: nothing was drawn twice. */
            CHECK(drawn > 200 && drawn == lit);
        }
        for (yy = 0; yy < H; yy++) {
            for (xx = 0; xx < W; xx++) {
                /* Flat colour of vertex a, (8, 8, 8): one unit in r and b, two in g. */
                uint16_t p = color[yy * W + xx];
                CHECK(p == 0 || p == VKVM_S3D_RGB565(8, 8, 8));
            }
        }
    }
    CHECK(canaries_intact());
    return 0;
}

/* ---- depth, culling, clipping ----------------------------------------------------------- */

static int test_depth_order_independent(void) {
    vkvm_s3d_state s;
    vkvm_s3d_vertex a[3], b[3];
    int order;
    flat_state(&s);
    s.flags = VKVM_S3D_DEPTH_TEST | VKVM_S3D_DEPTH_WRITE;
    a[0] = px(4, 4, -0.5f); a[1] = px(60, 4, -0.5f); a[2] = px(4, 44, -0.5f);
    b[0] = px(60, 44, 0.5f); b[1] = px(4, 4, 0.5f); b[2] = px(60, 4, 0.5f);
    a[0].r = 255; a[0].g = a[0].b = 0;      /* near: red */
    b[0].b = 255; b[0].r = b[0].g = 0;      /* far: blue */
    for (order = 0; order < 2; order++) {
        reset();
        if (order == 0) {
            vkvm_s3d_triangle(&target, &s, &a[0], &a[1], &a[2]);
            vkvm_s3d_triangle(&target, &s, &b[0], &b[1], &b[2]);
        } else {
            vkvm_s3d_triangle(&target, &s, &b[0], &b[1], &b[2]);
            vkvm_s3d_triangle(&target, &s, &a[0], &a[1], &a[2]);
        }
        /* (20, 10) is inside both; the near one must show. */
        CHECK(color[10 * W + 20] == VKVM_S3D_RGB565(255, 0, 0));
        /* Depth stored is the near one: z = -0.5 -> 0.25 of the range. */
        CHECK(abs((int) depth[10 * W + 20] - 16384) <= 2);
    }
    save("depth");
    return 0;
}

static int test_cull(void) {
    vkvm_s3d_state s;
    vkvm_s3d_vertex ccw[3];
    flat_state(&s);
    /* Counter-clockwise in NDC (y up) is clockwise on screen (y down). */
    ccw[0] = px(10, 40, 0); ccw[1] = px(50, 40, 0); ccw[2] = px(30, 5, 0);
    s.cull = VKVM_S3D_CULL_BACK;
    reset();
    CHECK(vkvm_s3d_triangle(&target, &s, &ccw[0], &ccw[1], &ccw[2]) > 0);
    reset();
    CHECK(vkvm_s3d_triangle(&target, &s, &ccw[0], &ccw[2], &ccw[1]) == 0);
    s.cull = VKVM_S3D_CULL_FRONT;
    reset();
    CHECK(vkvm_s3d_triangle(&target, &s, &ccw[0], &ccw[1], &ccw[2]) == 0);
    CHECK(vkvm_s3d_triangle(&target, &s, &ccw[0], &ccw[2], &ccw[1]) > 0);
    return 0;
}

static int test_near_clip(void) {
    vkvm_s3d_state s;
    vkvm_s3d_mat4 proj;
    vkvm_s3d_vertex v[3];
    long n;
    int yy, xx, any_near = 0;
    flat_state(&s);
    s.flags = VKVM_S3D_DEPTH_TEST | VKVM_S3D_DEPTH_WRITE;
    vkvm_s3d_perspective(&proj, 1.0f, (float) W / H, 1.0f, 100.0f);

    /* Wholly behind the eye: nothing. */
    reset();
    vkvm_s3d_transform(&proj, -1, -1, 5, &v[0]);
    vkvm_s3d_transform(&proj, 1, -1, 5, &v[1]);
    vkvm_s3d_transform(&proj, 0, 1, 5, &v[2]);
    CHECK(vkvm_s3d_triangle(&target, &s, &v[0], &v[1], &v[2]) == 0);

    /* A floor running from behind the eye to far ahead: drawn, depth stays in range. */
    reset();
    vkvm_s3d_transform(&proj, -50, -1, 10, &v[0]);
    vkvm_s3d_transform(&proj, 50, -1, 10, &v[1]);
    vkvm_s3d_transform(&proj, 0, -1, -60, &v[2]);
    n = vkvm_s3d_triangle(&target, &s, &v[0], &v[1], &v[2]);
    CHECK(n > 0);
    for (yy = 0; yy < H; yy++) {
        for (xx = 0; xx < W; xx++) {
            uint16_t d = depth[yy * W + xx];
            if (d != 0xFFFF && d < 0x8000) any_near = 1;
        }
    }
    /* The near part of the floor is at the near plane, so some depths are small. */
    CHECK(any_near);
    CHECK(canaries_intact());
    save("near-clip");
    return 0;
}

static int test_huge_offscreen(void) {
    vkvm_s3d_state s;
    vkvm_s3d_vertex v[3];
    flat_state(&s);
    reset();
    v[0] = px(-1e6f, -1e6f, 0);
    v[1] = px(1e6f, -1e6f, 0);
    v[2] = px(0, 1e6f, 0);
    CHECK(vkvm_s3d_triangle(&target, &s, &v[0], &v[1], &v[2]) == W * H);
    CHECK(canaries_intact());

    /* A viewport smaller than the target clamps the same way. */
    reset();
    s.vx = 10; s.vy = 8; s.vw = 20; s.vh = 16;
    v[0] = px(-1e6f, -1e6f, 0);
    v[1] = px(1e6f, -1e6f, 0);
    v[2] = px(0, 1e6f, 0);
    /* px() maps to NDC of the whole target, which the viewport rescales; still covers it. */
    CHECK(vkvm_s3d_triangle(&target, &s, &v[0], &v[1], &v[2]) == 20 * 16);
    CHECK(color[7 * W + 15] == 0 && color[8 * W + 9] == 0 && color[8 * W + 10] != 0);
    CHECK(canaries_intact());
    return 0;
}

/* ---- shading and texture ---------------------------------------------------------------- */

static int test_gouraud(void) {
    vkvm_s3d_state s;
    vkvm_s3d_vertex v[3];
    uint16_t c;
    flat_state(&s);
    s.flags = VKVM_S3D_GOURAUD;
    reset();
    v[0] = px(0, 0, 0);  v[0].r = 0;   v[0].g = 0; v[0].b = 0;
    v[1] = px(64, 0, 0); v[1].r = 255; v[1].g = 0; v[1].b = 0;
    v[2] = px(0, 48, 0); v[2].r = 0;   v[2].g = 0; v[2].b = 255;
    vkvm_s3d_triangle(&target, &s, &v[0], &v[1], &v[2]);
    /* At pixel (31, 0) the centre is x = 31.5: red = 255 * 31.5 / 64 = 125. */
    c = color[0 * W + 31];
    CHECK(abs((int) (c >> 11) - (125 >> 3)) <= 1);
    CHECK((c & 31) == 0);
    save("gouraud");
    return 0;
}

static int test_blend_and_key(void) {
    vkvm_s3d_state s;
    vkvm_s3d_vertex v[3];
    static const uint8_t texels[4] = { 0, 1, 1, 0 };   /* 2x2, index 0 keyed */
    static uint16_t palette[256];
    vkvm_s3d_texture tex = { texels, palette, VKVM_S3D_TEX_INDEX8, 1, 1 };
    flat_state(&s);
    palette[1] = VKVM_S3D_RGB565(248, 0, 0);

    /* HALF of white over black is half grey; ADD saturates; SUB floors. */
    v[0] = px(0, 0, 0); v[1] = px(64, 0, 0); v[2] = px(0, 48, 0);
    reset();
    s.blend = VKVM_S3D_BLEND_HALF;
    vkvm_s3d_clear(&target, VKVM_S3D_RGB565(255, 255, 255), 0xFFFF);
    v[0].r = v[0].g = v[0].b = 0;
    vkvm_s3d_triangle(&target, &s, &v[0], &v[1], &v[2]);
    CHECK(color[0] == VKVM_S3D_RGB565(120, 124, 120));
    s.blend = VKVM_S3D_BLEND_SUB;
    v[0].r = v[0].g = v[0].b = 255;
    vkvm_s3d_triangle(&target, &s, &v[0], &v[1], &v[2]);
    CHECK(color[0] == 0);
    s.blend = VKVM_S3D_BLEND_ADD;
    vkvm_s3d_triangle(&target, &s, &v[0], &v[1], &v[2]);
    vkvm_s3d_triangle(&target, &s, &v[0], &v[1], &v[2]);
    CHECK(color[0] == 0xFFFF);
    s.blend = VKVM_S3D_BLEND_ALPHA;
    s.alpha = 0;
    v[0].r = v[0].g = v[0].b = 0;
    vkvm_s3d_triangle(&target, &s, &v[0], &v[1], &v[2]);
    CHECK(color[0] == 0xFFFF);

    /* Colour key: a 2x2 checker of keyed and red, stretched over 64x48 by u, v = 0..2. */
    reset();
    s.blend = VKVM_S3D_BLEND_REPLACE;
    s.texture = &tex;
    s.flags = VKVM_S3D_COLOR_KEY;
    {
        vkvm_s3d_vertex q[4];
        long drawn;
        q[0] = px(0, 0, 0);   q[0].u = 0; q[0].v = 0;
        q[1] = px(64, 0, 0);  q[1].u = 2; q[1].v = 0;
        q[2] = px(64, 48, 0); q[2].u = 2; q[2].v = 2;
        q[3] = px(0, 48, 0);  q[3].u = 0; q[3].v = 2;
        drawn = vkvm_s3d_triangle(&target, &s, &q[0], &q[1], &q[2])
              + vkvm_s3d_triangle(&target, &s, &q[0], &q[2], &q[3]);
        CHECK(drawn == W * H / 2);
        CHECK(color[0] == 0);                               /* texel (0,0): keyed */
        CHECK(color[0 * W + 40] == palette[1]);             /* texel (1,0): red */
        CHECK(color[30 * W + 10] == palette[1]);            /* texel (0,1): red */
    }
    save("color-key");
    return 0;
}

/*
 * A textured floor in perspective. The exact texture coordinate at each pixel is computed
 * by intersecting the pixel's ray with the floor plane; perspective-correct sampling must
 * match it nearly everywhere, and must do clearly better than affine.
 */
static int count_wrong_texels(uint32_t flags) {
    static uint16_t texels[64 * 64];
    vkvm_s3d_texture tex = { texels, NULL, VKVM_S3D_TEX_RGB565, 6, 6 };
    vkvm_s3d_state s;
    vkvm_s3d_mat4 proj;
    vkvm_s3d_vertex q[4];
    float fovy = 1.0f, aspect = (float) W / H, f = 1.0f / tanf(fovy * 0.5f);
    int i, xx, yy, wrong = 0, total = 0;

    /* Each texel's colour encodes its coordinates: r = u, b = v (5 bits each). */
    for (i = 0; i < 64 * 64; i++) {
        texels[i] = (uint16_t) (((i & 31) << 11) | ((i >> 6) & 31));
    }
    flat_state(&s);
    s.texture = &tex;
    s.flags = flags;
    vkvm_s3d_perspective(&proj, fovy, aspect, 0.5f, 100.0f);
    /* Floor y = -1 from z = -2 to z = -20, x from -4 to 4; u = 0..32, v = 0..32. */
    vkvm_s3d_transform(&proj, -4, -1, -2, &q[0]);  q[0].u = 0;  q[0].v = 0;
    vkvm_s3d_transform(&proj, 4, -1, -2, &q[1]);   q[1].u = 32; q[1].v = 0;
    vkvm_s3d_transform(&proj, 4, -1, -20, &q[2]);  q[2].u = 32; q[2].v = 32;
    vkvm_s3d_transform(&proj, -4, -1, -20, &q[3]); q[3].u = 0;  q[3].v = 32;
    reset();
    vkvm_s3d_triangle(&target, &s, &q[0], &q[1], &q[2]);
    vkvm_s3d_triangle(&target, &s, &q[0], &q[2], &q[3]);

    for (yy = 0; yy < H; yy++) {
        for (xx = 0; xx < W; xx++) {
            uint16_t c = color[yy * W + xx];
            /* Ray through the pixel centre: direction (nx * aspect / f, ny / f, -1). */
            float nx = (xx + 0.5f) / W * 2 - 1, ny = 1 - (yy + 0.5f) / H * 2;
            float dx = nx * aspect / f, dy = ny / f, t, wx, wz, u, v;
            int eu, ev, gu, gv;
            if (dy >= 0) continue;
            t = -1.0f / dy;
            wx = dx * t;
            wz = -t;
            if (wz > -2.05f || wz < -19.95f || wx < -3.95f || wx > 3.95f) continue;
            u = (wx + 4) * 4;
            v = (-2 - wz) * 32 / 18;
            /* Skip texel boundaries, where rounding may pick either side. */
            if (fabsf(u - floorf(u + 0.5f)) < 0.15f || fabsf(v - floorf(v + 0.5f)) < 0.15f)
                continue;
            eu = (int) u & 31;
            ev = (int) v & 31;
            gu = c >> 11;
            gv = c & 31;
            total++;
            wrong += (gu != eu || gv != ev);
        }
    }
    return total ? wrong * 1000 / total : 1000;  /* per mille */
}

static int test_perspective_texture(void) {
    int persp = count_wrong_texels(VKVM_S3D_PERSPECTIVE);
    int affine = count_wrong_texels(0);
    printf("  texture: perspective %d/1000 wrong, affine %d/1000 wrong\n", persp, affine);
    CHECK(persp <= 10);
    CHECK(affine > persp * 5 + 50);
    count_wrong_texels(VKVM_S3D_PERSPECTIVE);
    save("perspective-floor");
    return 0;
}

/* Steep horizontal perspective, with a short final span wholly inside the viewport. */
static int test_perspective_texture_span_tail(void) {
    uint16_t texels[64];
    vkvm_s3d_texture tex = { texels, NULL, VKVM_S3D_TEX_RGB565, 6, 0 };
    vkvm_s3d_vertex a = px(0, 0, 0), b = px(4.25f, 0, 0), c = px(0, 40, 0);
    vkvm_s3d_state s;
    int i;

    for (i = 0; i < 64; i++) texels[i] = (uint16_t) (i + 1);
    flat_state(&s);
    s.flags = VKVM_S3D_PERSPECTIVE;
    s.texture = &tex;
    b.w = 16; b.x *= b.w; b.y *= b.w; b.u = 64;
    reset();
    vkvm_s3d_triangle(&target, &s, &a, &b, &c);

    printf("  span tail texels: %d %d %d %d\n",
           color[0] - 1, color[1] - 1, color[2] - 1, color[3] - 1);
    for (i = 0; i < 4; i++) {
        /* Horizontal barycentric weight of b and its reciprocal-W correction. */
        float w = (i + 0.5f) / 4.25f;
        int expected = (int) (64 * w / (16 * (1 - w) + w));
        CHECK(color[i] == expected + 1);
    }
    CHECK(color[4] == 0);
    return 0;
}

static int test_matrices(void) {
    vkvm_s3d_mat4 a, b, c;
    vkvm_s3d_vertex v;
    vkvm_s3d_translate(&a, 1, 2, 3);
    vkvm_s3d_scale(&b, 2, 2, 2);
    vkvm_s3d_mul(&c, &a, &b);           /* scale, then translate */
    vkvm_s3d_transform(&c, 1, 1, 1, &v);
    CHECK(v.x == 3 && v.y == 4 && v.z == 5 && v.w == 1);
    vkvm_s3d_rotate(&a, 1.5707963f, 0, 0, 1);  /* +90 degrees about z: x -> y */
    vkvm_s3d_transform(&a, 1, 0, 0, &v);
    CHECK(fabsf(v.x) < 1e-6f && fabsf(v.y - 1) < 1e-6f);
    vkvm_s3d_mul(&a, &a, &a);           /* aliasing: 180 degrees */
    vkvm_s3d_transform(&a, 1, 0, 0, &v);
    CHECK(fabsf(v.x + 1) < 1e-6f);
    vkvm_s3d_perspective(&a, 1.0f, 1.0f, 1.0f, 10.0f);
    vkvm_s3d_transform(&a, 0, 0, -1, &v);
    CHECK(fabsf(v.z / v.w + 1) < 1e-5f);  /* near plane -> NDC -1 */
    vkvm_s3d_transform(&a, 0, 0, -10, &v);
    CHECK(fabsf(v.z / v.w - 1) < 1e-5f);  /* far plane -> NDC +1 */
    vkvm_s3d_ortho(&a, -2, 2, -1, 1, 0, 10);
    vkvm_s3d_transform(&a, 2, 1, -10, &v);
    CHECK(v.x == 1 && v.y == 1 && fabsf(v.z - 1) < 1e-6f);
    return 0;
}

int main(int argc, char **argv) {
    struct { const char *name; int (*fn)(void); } tests[] = {
        { "matrices", test_matrices },
        { "coverage matches the pixel-centre rule", test_coverage_matches_reference },
        { "shared edges: no gap, no overlap", test_shared_edges_no_gap_no_overlap },
        { "depth is independent of draw order", test_depth_order_independent },
        { "back and front culling", test_cull },
        { "near-plane clipping", test_near_clip },
        { "huge and off-screen triangles stay in bounds", test_huge_offscreen },
        { "Gouraud interpolation", test_gouraud },
        { "blend modes and colour key", test_blend_and_key },
        { "perspective-correct texture", test_perspective_texture },
        { "perspective texture span tail", test_perspective_texture_span_tail },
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
