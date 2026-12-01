/*
 * m3dview: draws a Mascot Capsule figure to a PPM, for looking at real data on a desktop.
 *
 *   m3dview [options] OUT.ppm FIGURE.mbac
 *     -t FILE.bmp     a texture (repeat in texture-index order)
 *     -a FILE.mtra    an action table
 *     -n N            action index (default 0)
 *     -f F            frame (default 0)
 *     -y DEG          turn the figure about the vertical axis (default 30)
 *     -x DEG          tilt it (default -20)
 *     -s WxH          image size (default 240x320)
 *     -p MASK         pattern mask (default all)
 *     -c              no back-face culling
 *     -u              turn the figure upright (a half turn about z)
 *     -i              print what was loaded and stop
 *
 * The camera is placed to frame the posed figure, so no knowledge of the game's own camera
 * is needed. The view follows the engine's convention -- +x right, +y down, +z away from
 * the eye -- so front and back faces are what the engine would cull. -u turns the figure a
 * half turn about the view axis first, for models built with +y up.
 */
#include "vkvm_micro3d.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_TEX 16

static uint8_t *slurp(const char *path, size_t *len) {
    FILE *f = fopen(path, "rb");
    uint8_t *buf;
    long n;
    if (!f) { perror(path); exit(2); }
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    fseek(f, 0, SEEK_SET);
    buf = (uint8_t *) malloc((size_t) n + 1);
    if (!buf || fread(buf, 1, (size_t) n, f) != (size_t) n) { perror(path); exit(2); }
    fclose(f);
    *len = (size_t) n;
    return buf;
}

static const char *errname(int e) {
    switch (e) {
    case VKVM_M3D_ERR_FORMAT: return "format";
    case VKVM_M3D_ERR_VERSION: return "version";
    case VKVM_M3D_ERR_TRUNCATED: return "truncated";
    case VKVM_M3D_ERR_NOMEM: return "nomem";
    case VKVM_M3D_ERR_UNSUPPORTED: return "unsupported";
    default: return "ok";
    }
}

int main(int argc, char **argv) {
    const char *tex_path[MAX_TEX], *mtra = NULL, *out, *mbac;
    int ntex = 0, action = 0, cull = 1, info = 0, upright = 0, W = 240, H = 320, i, e, opt;
    float frame = 0, yaw = 30, pitch = -20;
    uint32_t pattern = 0xFFFFFFFFu;
    static uint8_t arena_mem[4 << 20];
    vkvm_m3d_arena arena;
    vkvm_m3d_figure fig;
    vkvm_m3d_actions act;
    vkvm_s3d_texture tex[MAX_TEX];
    uint8_t *data;
    size_t len;

    for (opt = 1; opt < argc && argv[opt][0] == '-'; opt++) {
        char o = argv[opt][1];
        const char *v = opt + 1 < argc ? argv[opt + 1] : "";
        if (o == 'c') { cull = 0; continue; }
        if (o == 'i') { info = 1; continue; }
        if (o == 'u') { upright = 1; continue; }
        opt++;
        switch (o) {
        case 't': if (ntex < MAX_TEX) tex_path[ntex++] = v; break;
        case 'a': mtra = v; break;
        case 'n': action = atoi(v); break;
        case 'f': frame = (float) atof(v); break;
        case 'y': yaw = (float) atof(v); break;
        case 'x': pitch = (float) atof(v); break;
        case 's': sscanf(v, "%dx%d", &W, &H); break;
        case 'p': pattern = (uint32_t) strtoul(v, NULL, 0); break;
        default: fprintf(stderr, "unknown option -%c\n", o); return 2;
        }
    }
    if (argc - opt != 2) {
        fprintf(stderr, "usage: m3dview [options] OUT.ppm FIGURE.mbac\n");
        return 2;
    }
    out = argv[opt];
    mbac = argv[opt + 1];

    vkvm_m3d_arena_init(&arena, arena_mem, sizeof arena_mem);
    data = slurp(mbac, &len);
    e = vkvm_m3d_figure_load(&fig, data, len, &arena);
    if (e) { fprintf(stderr, "%s: %s\n", mbac, errname(e)); return 1; }
    printf("figure v%d: %d vertices%s, %d bones, %d polygons, %d textures, %d patterns"
           " (%ld bytes estimated, %zu used)\n",
           fig.version, fig.num_vertices, fig.normals ? " with normals" : "", fig.num_bones,
           fig.num_polys, fig.num_textures, fig.num_patterns,
           vkvm_m3d_figure_bytes(data, len), arena.used);

    memset(tex, 0, sizeof tex);
    for (i = 0; i < ntex; i++) {
        size_t tl;
        uint8_t *td = slurp(tex_path[i], &tl);
        e = vkvm_m3d_bmp_load(&tex[i], td, tl, &arena);
        if (e) { fprintf(stderr, "%s: %s\n", tex_path[i], errname(e)); return 1; }
        printf("texture %d: %dx%d\n", i, 1 << tex[i].log2_w, 1 << tex[i].log2_h);
    }

    memset(&act, 0, sizeof act);
    if (mtra) {
        size_t al;
        uint8_t *ad = slurp(mtra, &al);
        vkvm_m3d_arena count;
        vkvm_m3d_arena_init(&count, NULL, 0);
        e = vkvm_m3d_actions_load(&act, ad, al, &count);
        if (!e) e = vkvm_m3d_actions_load(&act, ad, al, &arena);
        if (e) { fprintf(stderr, "%s: %s\n", mtra, errname(e)); return 1; }
        printf("actions v%d: %d actions over %d bones (%zu bytes)\n",
               act.version, act.num_actions, act.num_bones, count.used);
        for (i = 0; i < act.num_actions; i++) {
            printf("  action %d: %d keyframes, %d pattern changes\n", i,
                   act.actions[i].keyframes, act.actions[i].num_dynamic);
        }
    }
    if (info) return 0;

    {
        float (*bones)[12] = malloc(sizeof(float[12]) * (size_t) fig.num_bones);
        float (*xyz)[3] = malloc(sizeof(float[3]) * (size_t) fig.num_vertices);
        float (*nrm)[3] = malloc(sizeof(float[3]) * (size_t) fig.num_vertices);
        float lo[3] = { 1e9f, 1e9f, 1e9f }, hi[3] = { -1e9f, -1e9f, -1e9f }, c[3], rad = 0;
        uint16_t *color = calloc((size_t) W * H, 2), *depth = calloc((size_t) W * H, 2);
        vkvm_s3d_target t;
        vkvm_s3d_state s;
        vkvm_s3d_mat4 proj, view, m, tmp;
        vkvm_m3d_render r;
        long drawn;
        FILE *f;
        int k;

        vkvm_m3d_pose(&fig, mtra ? &act : NULL, action, (int32_t) (frame * 65536.0f), bones);
        vkvm_m3d_skin(&fig, (const float (*)[12]) bones, xyz, nrm);
        if (mtra) {
            uint32_t p = vkvm_m3d_action_pattern(&act, action, (int32_t) (frame * 65536.0f));
            if (p) pattern = p;
        }
        for (i = 0; i < fig.num_vertices; i++) {
            for (k = 0; k < 3; k++) {
                if (xyz[i][k] < lo[k]) lo[k] = xyz[i][k];
                if (xyz[i][k] > hi[k]) hi[k] = xyz[i][k];
            }
        }
        for (k = 0; k < 3; k++) c[k] = (lo[k] + hi[k]) * 0.5f;
        for (i = 0; i < fig.num_vertices; i++) {
            float dx = xyz[i][0] - c[0], dy = xyz[i][1] - c[1], dz = xyz[i][2] - c[2];
            float d = sqrtf(dx * dx + dy * dy + dz * dz);
            if (d > rad) rad = d;
        }
        printf("posed bounds: (%.0f %.0f %.0f) .. (%.0f %.0f %.0f)\n",
               (double) lo[0], (double) lo[1], (double) lo[2],
               (double) hi[0], (double) hi[1], (double) hi[2]);

        /*
         * model -> centred -> (upright) -> turned -> pushed away along +z, the engine's
         * forward. The engine's view space is OpenGL's with y and z negated, a half turn
         * about x, so that turn goes in before the OpenGL-style perspective.
         */
        vkvm_s3d_translate(&m, -c[0], -c[1], -c[2]);
        if (upright) {
            vkvm_s3d_rotate(&tmp, 3.14159265f, 0, 0, 1);
            vkvm_s3d_mul(&m, &tmp, &m);
        }
        vkvm_s3d_rotate(&tmp, yaw * 0.0174533f, 0, 1, 0);
        vkvm_s3d_mul(&m, &tmp, &m);
        vkvm_s3d_rotate(&tmp, pitch * 0.0174533f, 1, 0, 0);
        vkvm_s3d_mul(&m, &tmp, &m);
        vkvm_s3d_translate(&view, 0, 0, rad * 2.6f);
        vkvm_s3d_mul(&m, &view, &m);
        vkvm_s3d_rotate(&view, 3.14159265f, 1, 0, 0);
        vkvm_s3d_mul(&m, &view, &m);
        vkvm_s3d_perspective(&proj, 0.8f, (float) W / H, rad * 0.2f, rad * 6.0f);
        vkvm_s3d_mul(&m, &proj, &m);

        t.color = color; t.depth = depth; t.width = W; t.height = H; t.stride = W;
        vkvm_s3d_clear(&t, VKVM_S3D_RGB565(40, 48, 64), 0xFFFF);
        vkvm_s3d_state_init(&s, &t);
        memset(&r, 0, sizeof r);
        r.mvp = &m;
        r.textures = tex;
        r.num_textures = ntex;
        r.pattern = pattern;
        r.lighting = 1;
        r.light_dir[0] = 0.3f; r.light_dir[1] = 0.8f; r.light_dir[2] = 0.5f;
        r.ambient = 0.45f;
        r.diffuse = 0.6f;
        r.semi_transparent = 1;
        r.cull = cull;
        r.depth = 1;
        drawn = vkvm_m3d_draw(&t, &s, &fig, (const float (*)[3]) xyz,
                              (const float (*)[3]) nrm, &r);
        printf("drew %ld pixels\n", drawn);

        f = fopen(out, "wb");
        if (!f) { perror(out); return 2; }
        fprintf(f, "P6\n%d %d\n255\n", W, H);
        for (i = 0; i < W * H; i++) {
            fputc((color[i] >> 11) << 3, f);
            fputc(((color[i] >> 5) & 63) << 2, f);
            fputc((color[i] & 31) << 3, f);
        }
        fclose(f);
    }
    return 0;
}
