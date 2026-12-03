/* mvconv.c - movie video for the PSP port (2026-11-27): raw RGB24 frames (stdin, W x H from ffmpeg) -> NAME.mvd.
 * The PSP draws each frame as a GE DXT1 texture, so the decoder only inflates and XORs (port/glue/mov.c):
 *   - every frame is DXT1-encoded in GE layout (row-major 4x4 blocks of 8 bytes: u32 indices, two bits per texel,
 *     row-major, leftmost texel in the low bits; u16 colour 0, u16 colour 1, RGB565 red high; colour 0 > colour 1);
 *   - a block whose previous-frame block is within REUSE_T (sum of squared RGB error per texel) of the new encoding
 *     keeps the previous block (conditional replenishment: unchanged areas cost nothing);
 *   - the frame is stored as zlib(frame XOR previous frame); frame 0 against zeros.
 * File (little-endian): 0 "RE4M", 4 u32 w, 8 u32 h, 12 u32 frames, 16 u32 fps numerator, 20 u32 fps denominator,
 *   24 u32 largest compressed frame, 28..63 zero, 64: frames x (u32 offset, u32 size) from the file start, then the data.
 * usage: mvconv OUT.mvd W H FPS_NUM FPS_DEN < rgb24   (prints "frames N bytes B reused_pct P") */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <math.h>
#include <zlib.h>

#define REUSE_T 24.0

static void put32(uint8_t *p, uint32_t v) { p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24; }
static int rgb565(const float *c)
{
    int r = (int)lrintf(c[0] * 31.f / 255.f), g = (int)lrintf(c[1] * 63.f / 255.f), b = (int)lrintf(c[2] * 31.f / 255.f);
    r = r < 0 ? 0 : r > 31 ? 31 : r; g = g < 0 ? 0 : g > 63 ? 63 : g; b = b < 0 ? 0 : b > 31 ? 31 : b;
    return r << 11 | g << 5 | b;
}
static void unpack(int c, float *o) { o[0] = (c >> 11 & 31) * 255.f / 31.f; o[1] = (c >> 5 & 63) * 255.f / 63.f; o[2] = (c & 31) * 255.f / 31.f; }

/* the block's palette (GE DXT1 decode) */
static void palette(const uint8_t *blk, float pal[4][3])
{
    int c0 = blk[4] | blk[5] << 8, c1 = blk[6] | blk[7] << 8;
    unpack(c0, pal[0]); unpack(c1, pal[1]);
    for (int k = 0; k < 3; k++) {
        if (c0 > c1) { pal[2][k] = (2 * pal[0][k] + pal[1][k]) / 3; pal[3][k] = (pal[0][k] + 2 * pal[1][k]) / 3; }
        else { pal[2][k] = (pal[0][k] + pal[1][k]) / 2; pal[3][k] = 0; }
    }
}
/* squared error of blk against the 16 texels px */
static double blk_err(const uint8_t *blk, const float px[16][3])
{
    float pal[4][3];
    palette(blk, pal);
    uint32_t idx = blk[0] | blk[1] << 8 | blk[2] << 16 | (uint32_t)blk[3] << 24;
    double e = 0;
    for (int i = 0; i < 16; i++) {
        const float *q = pal[idx >> (2 * i) & 3];
        for (int k = 0; k < 3; k++) { double d = px[i][k] - q[k]; e += d * d; }
    }
    return e;
}
/* indices for endpoints c0 > c1 (4 colours); writes the block, returns its error */
static double assign(int c0, int c1, const float px[16][3], uint8_t *blk)
{
    if (c0 < c1) { int t = c0; c0 = c1; c1 = t; }
    blk[4] = c0; blk[5] = c0 >> 8; blk[6] = c1; blk[7] = c1 >> 8;
    float pal[4][3];
    palette(blk, pal);
    uint32_t idx = 0;
    double e = 0;
    for (int i = 0; i < 16; i++) {
        int best = 0; double bd = 1e30;
        for (int j = 0; j < (c0 > c1 ? 4 : 2); j++) {
            double d = 0;
            for (int k = 0; k < 3; k++) { double t = px[i][k] - pal[j][k]; d += t * t; }
            if (d < bd) { bd = d; best = j; }
        }
        idx |= (uint32_t)best << (2 * i);
        e += bd;
    }
    put32(blk, idx);
    return e;
}
static double encode_block(const float px[16][3], uint8_t *blk)
{
    float mean[3] = {0, 0, 0}, cov[6] = {0}, ax[3] = {1, 1, 1};
    for (int i = 0; i < 16; i++) for (int k = 0; k < 3; k++) mean[k] += px[i][k] / 16;
    for (int i = 0; i < 16; i++) {
        float d[3] = {px[i][0] - mean[0], px[i][1] - mean[1], px[i][2] - mean[2]};
        cov[0] += d[0] * d[0]; cov[1] += d[0] * d[1]; cov[2] += d[0] * d[2]; cov[3] += d[1] * d[1]; cov[4] += d[1] * d[2]; cov[5] += d[2] * d[2];
    }
    for (int it = 0; it < 8; it++) {
        float n[3] = {cov[0] * ax[0] + cov[1] * ax[1] + cov[2] * ax[2], cov[1] * ax[0] + cov[3] * ax[1] + cov[4] * ax[2],
                      cov[2] * ax[0] + cov[4] * ax[1] + cov[5] * ax[2]};
        float l = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
        if (l < 1e-6f) break;
        for (int k = 0; k < 3; k++) ax[k] = n[k] / l;
    }
    float lo = 1e30f, hi = -1e30f;
    for (int i = 0; i < 16; i++) {
        float t = (px[i][0] - mean[0]) * ax[0] + (px[i][1] - mean[1]) * ax[1] + (px[i][2] - mean[2]) * ax[2];
        if (t < lo) lo = t;
        if (t > hi) hi = t;
    }
    float a[3], b[3];
    for (int k = 0; k < 3; k++) { a[k] = mean[k] + ax[k] * hi; b[k] = mean[k] + ax[k] * lo; }
    int c0 = rgb565(a), c1 = rgb565(b);
    if (c0 == c1) {                                   /* flat block: 4-colour mode needs c0 > c1 */
        if (c1 > 0) c1--; else c0++;
    }
    uint8_t t1[8];
    double e = assign(c0, c1, px, blk);
    /* one least-squares refit of the endpoints for the chosen indices */
    static const float w0[4] = {1, 0, 2.f / 3, 1.f / 3};
    uint32_t idx = blk[0] | blk[1] << 8 | blk[2] << 16 | (uint32_t)blk[3] << 24;
    double aa = 0, bb = 0, ab = 0, ax2[3] = {0}, bx[3] = {0};
    for (int i = 0; i < 16; i++) {
        float w = w0[idx >> (2 * i) & 3], v = 1 - w;
        aa += w * w; bb += v * v; ab += w * v;
        for (int k = 0; k < 3; k++) { ax2[k] += w * px[i][k]; bx[k] += v * px[i][k]; }
    }
    double det = aa * bb - ab * ab;
    if (fabs(det) > 1e-6) {
        float p[3], q[3];
        for (int k = 0; k < 3; k++) { p[k] = (float)((ax2[k] * bb - bx[k] * ab) / det); q[k] = (float)((bx[k] * aa - ax2[k] * ab) / det); }
        int d0 = rgb565(p), d1 = rgb565(q);
        if (d0 == d1) { if (d1 > 0) d1--; else d0++; }
        double e1 = assign(d0, d1, px, t1);
        if (e1 < e) { memcpy(blk, t1, 8); e = e1; }
    }
    return e;
}

int main(int argc, char **argv)
{
    if (argc != 6) { fprintf(stderr, "usage: mvconv OUT.mvd W H FPS_NUM FPS_DEN < rgb24\n"); return 2; }
    int w = atoi(argv[2]), h = atoi(argv[3]);
    if (w % 4 || h % 4) { fprintf(stderr, "mvconv: W and H must be multiples of 4\n"); return 2; }
    size_t fsz = (size_t)w * h * 3, dsz = (size_t)w * h / 2;
    uint8_t *rgb = malloc(fsz), *prev = calloc(dsz, 1), *cur = malloc(dsz), *x = malloc(dsz);
    uLong cap = compressBound(dsz);
    uint8_t *z = malloc(cap);
    uint8_t **data = NULL;
    uint32_t *sizes = NULL, n = 0, maxz = 0;
    uint64_t reused = 0, blocks = 0, total = 0;
    while (fread(rgb, 1, fsz, stdin) == fsz) {
        for (int by = 0; by < h / 4; by++)
            for (int bx = 0; bx < w / 4; bx++) {
                float px[16][3];
                for (int i = 0; i < 16; i++) {
                    const uint8_t *s = rgb + ((size_t)(by * 4 + i / 4) * w + bx * 4 + i % 4) * 3;
                    px[i][0] = s[0]; px[i][1] = s[1]; px[i][2] = s[2];
                }
                size_t o = ((size_t)by * (w / 4) + bx) * 8;
                double e = encode_block(px, cur + o);
                if (n > 0 && blk_err(prev + o, px) <= e + REUSE_T * 16) { memcpy(cur + o, prev + o, 8); reused++; }
                blocks++;
            }
        for (size_t i = 0; i < dsz; i++) x[i] = cur[i] ^ prev[i];
        uLongf zl = cap;
        if (compress2(z, &zl, x, dsz, 9) != Z_OK) { fprintf(stderr, "mvconv: zlib\n"); return 1; }
        data = realloc(data, (n + 1) * sizeof *data);
        sizes = realloc(sizes, (n + 1) * sizeof *sizes);
        data[n] = malloc(zl); memcpy(data[n], z, zl); sizes[n] = (uint32_t)zl;
        if (zl > maxz) maxz = (uint32_t)zl;
        total += zl;
        memcpy(prev, cur, dsz);
        n++;
    }
    FILE *out = fopen(argv[1], "wb");
    if (!out) { perror(argv[1]); return 1; }
    uint8_t hd[64] = {0};
    memcpy(hd, "RE4M", 4); put32(hd + 4, w); put32(hd + 8, h); put32(hd + 12, n);
    put32(hd + 16, (uint32_t)atoi(argv[4])); put32(hd + 20, (uint32_t)atoi(argv[5])); put32(hd + 24, maxz);
    fwrite(hd, 1, 64, out);
    uint32_t off = 64 + n * 8;
    for (uint32_t i = 0; i < n; i++) { uint8_t e[8]; put32(e, off); put32(e + 4, sizes[i]); fwrite(e, 1, 8, out); off += sizes[i]; }
    for (uint32_t i = 0; i < n; i++) fwrite(data[i], 1, sizes[i], out);
    fclose(out);
    printf("frames %u bytes %llu max %u reused_pct %d\n", n, (unsigned long long)(64 + n * 8 + total), maxz,
           blocks ? (int)(reused * 100 / blocks) : 0);
    return 0;
}
