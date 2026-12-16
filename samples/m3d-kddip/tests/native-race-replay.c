/* SPDX-License-Identifier: MIT */
/*
 * Host-only visual test: replay Java batches into the actual microMIDP C
 * rasterizer. Only the KDDIP API boundary and LCDUI 2D calls are recorded;
 * this path does not run the KNI bridge or the phoneME VM.
 */
#include "vkvm_soft3d.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { W=240, H=320 };
static uint16_t color[W*H], depth[W*H];
static const vkvm_s3d_target target = {color, depth, W,H,W};
static vkvm_s3d_state state;
static vkvm_s3d_mat4 projection;

static void fail(const char *message) {
    fprintf(stderr, "%s\n", message);
    exit(1);
}

static uint16_t rgb565(int c) {
    return VKVM_S3D_RGB565(c >> 16, c >> 8, c);
}

static void pixel(int x, int y, uint16_t value) {
    if (x >= 0 && x < W && y >= 0 && y < H) color[y*W+x] = value;
}

static void rectangle(int x, int y, int w, int h, uint16_t value) {
    for (int j=y; j<y+h; j++)
        for (int i=x; i<x+w; i++) pixel(i,j,value);
}

static void line(int x, int y, int xx, int yy, uint16_t value) {
    int dx=abs(xx-x), dy=abs(yy-y), sx=xx>x?1:-1, sy=yy>y?1:-1;
    int e=dx-dy;
    for (;;) {
        pixel(x,y,value);
        if (x == xx && y == yy) return;
        int t=e*2;
        if (t > -dy) { e -= dy; x += sx; }
        if (t < dx) { e += dx; y += sy; }
    }
}

static void begin(int cx, int cy, int n, int f, int a, int b,
                  int x, int y, int w, int h) {
    if (n < 1 || f <= n || w < 1 || h < 1 || a < 1 || b < 1) fail("invalid camera state");
    vkvm_s3d_state_init(&state, &target);
    state.vx=x; state.vy=y; state.vw=w; state.vh=h;
    state.cull=VKVM_S3D_CULL_NONE;
    state.flags=VKVM_S3D_PERSPECTIVE | VKVM_S3D_GOURAUD |
                VKVM_S3D_DEPTH_TEST | VKVM_S3D_DEPTH_WRITE;
    memset(depth,0xff,sizeof depth);
    memset(&projection,0,sizeof projection);
    /* Convert the JBlend near-plane width/height and pixel center to clip space.
     * World coordinates in these batches are already camera relative. */
    projection.m[0]=2.0f * (W * (float)n / a) / w;
    projection.m[2]=2.0f * (cx-x) / w - 1.0f;
    projection.m[5]=-2.0f * (H * (float)n / b) / h;
    projection.m[6]=1.0f - 2.0f * (cy-y) / h;
    projection.m[10]=(float)(f+n)/(f-n);
    projection.m[11]=-2.0f*f*n/(f-n);
    projection.m[14]=1.0f;
}

static int consume(FILE *in) {
    char op;
    int active=0, visible=0, total=0;
    long samples=0;
    while (fscanf(in," %c",&op)==1) {
        int v[10]={0};
        int count = op=='P'||op=='T' ? 10 : op=='R'||op=='L' ? 5 : op=='F' ? 0 : -1;
        if (count < 0) fail("bad replay operation");
        for (int i=0; i<count; i++)
            if (fscanf(in," %d",&v[i])!=1) fail("truncated replay");
        switch (op) {
        case 'P':
            if (active) fail("nested pass");
            begin(v[0],v[1],v[2],v[3],v[4],v[5],v[6],v[7],v[8],v[9]);
            active=1;
            break;
        case 'T': {
            vkvm_s3d_vertex q[3]={{0}};
            if (!active) fail("triangle outside pass");
            for (int i=0; i<3; i++) {
                int k=1+3*i;
                vkvm_s3d_transform(&projection,(float)v[k],(float)v[k+1],(float)v[k+2],&q[i]);
                q[i].r=(uint8_t)(v[0]>>16);
                q[i].g=(uint8_t)(v[0]>>8);
                q[i].b=(uint8_t)(v[0]);
            }
            long n=vkvm_s3d_triangle(&target,&state,&q[0],&q[1],&q[2]);
            if (n && !v[3] && !v[6] && !v[9]) fail("padding drew pixels");
            total++;
            if (n) visible++;
            samples += n;
            break;
        }
        case 'R':
            if (active) fail("LCDUI rectangle interrupted depth pass");
            rectangle(v[0],v[1],v[2],v[3],rgb565(v[4]));
            break;
        case 'L':
            if (active) fail("LCDUI line interrupted depth pass");
            line(v[0],v[1],v[2],v[3],rgb565(v[4]));
            break;
        case 'F':
            if (!active) fail("unexpected flush");
            active=0;
            break;
        }
    }
    if (active || visible < 25 || samples < 10000) fail("3D pass missing expected coverage");
    fprintf(stderr,"%d/%d triangles wrote %ld samples in actual microMIDP soft3d\n",visible,total,samples);
    return total;
}

int main(int argc, char **argv) {
    if (argc!=2) fail("usage: native-race-replay OUTPUT.ppm < TRACE");
    consume(stdin);
    FILE *out=fopen(argv[1],"wb");
    if (!out) fail("could not create output");
    fprintf(out,"P6\n%d %d\n255\n",W,H);
    for (int i=0; i<W*H; i++) {
        unsigned p=color[i], r=(p>>11)&31, g=(p>>5)&63, b=p&31;
        fputc((r<<3)|(r>>2),out);
        fputc((g<<2)|(g>>4),out);
        fputc((b<<3)|(b>>2),out);
    }
    if (fclose(out)!=0) fail("failed to write image");
    return 0;
}
