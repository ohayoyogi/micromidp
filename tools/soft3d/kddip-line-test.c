/*
 * KDDIP point and line rasterization regression. Part of micromidp, GPL-2.0-only.
 */
#include <assert.h>
#include <stdio.h>
#include "kddip_m3d_line.h"

enum { W = 128, H = 64 };
static uint16_t pixels[W * H], depth[W * H];
static const vkvm_s3d_target target = { pixels, depth, W, H, W };

static long draw(float ax, float ay, float az, float aw,
                 float bx, float by, float bz, float bw, int count) {
    vkvm_s3d_state s;
    vkvm_s3d_vertex in[2] = {
        {ax, ay, az, aw, 0, 0, 255, 0, 0},
        {bx, by, bz, bw, 0, 0, 255, 0, 0}
    }, out[4];
    vkvm_s3d_state_init(&s, &target);
    vkvm_s3d_clear(&target, 0, 65535);
    s.cull = VKVM_S3D_CULL_NONE;
    if (!kddip_expand_point_line(in, count, W, H, out)) return 0;
    return vkvm_s3d_triangle(&target, &s, out, out + 1, out + 2)
         + vkvm_s3d_triangle(&target, &s, out + 2, out + 1, out + 3);
}

int main(void) {
    long up = draw(-.25f, -.5f, 0, 1, .25f, .5f, 0, 1, 2);
    long down = draw(-.25f, .5f, 0, 1, .25f, -.5f, 0, 1, 2);
    long horizontal = draw(-.5f, 0, 0, 1, .5f, 0, 0, 1, 2);
    long vertical = draw(0, -.5f, 0, 1, 0, .5f, 0, 1, 2);
    assert(up >= 20 && up == down);
    assert(horizontal == 64 && vertical == 32);
    assert(draw(0, 0, 0, 1, 0, 0, 0, 1, 2) == 1);
    assert(draw(0, 0, 0, 1, 0, 0, 0, 1, 1) == 1);
    assert(draw(-.1f, 0, -2, -1, .5f, 0, 0, 1, 2) > 0);
    assert(draw(-.5f, 0, 2, 1, .5f, 0, 0, 1, 2) == 32);
    assert(draw(-.5f, 0, -2, 1, .5f, 0, -2, 1, 2) == 0);
    printf("KDDIP line: rising %ld, falling %ld, horizontal %ld, vertical %ld; point and clipping pass\n",
           up, down, horizontal, vertical);
    return 0;
}
