/* Occlusion bake rasterizer (2026-11-20), called by pvs.py. Offline only.
 *
 * usage: pvsrast IN.bin OUT.bin
 * IN (little-endian): u32 'PVR1', u32 face resolution N,
 *    u32 ntri, f32 tri[ntri][9]          occluders (world mm)
 *    u32 nbox, f32 box[nbox][6]          targets: min xyz, max xyz
 *    u32 nview, per view: u32 nsamp, f32 samp[nsamp][3]   camera sample points of a view cell
 * OUT: per view (nbox + 7) / 8 bytes, bit b set = box b visible from some sample of the view.
 *
 * Per sample a cube map (6 faces, 90 degrees, N x N) of the occluders' nearest 1/z (pixel centres covered). A box is
 * visible when, inside the screen rectangle of one of its depth slabs (widened by one pixel), some pixel's occluder is
 * farther than the slab's front: conservative (rectangle >= projection, front <= any point). A box holding the
 * sample is visible. */
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define NEAR 10.0f

static int N, ntri, nbox, nview;
static float *tri, *box;
static int *nsamp;
static float **samp;
static unsigned char *out;
static int bytes_per_view, next_view;
static pthread_mutex_t lk = PTHREAD_MUTEX_INITIALIZER;

/* face k: right, up, forward */
static const float F[6][3][3] = {
    {{0, 0, -1}, {0, 1, 0}, {1, 0, 0}},  {{0, 0, 1}, {0, 1, 0}, {-1, 0, 0}},
    {{1, 0, 0}, {0, 0, -1}, {0, 1, 0}},  {{1, 0, 0}, {0, 0, 1}, {0, -1, 0}},
    {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}},   {{-1, 0, 0}, {0, 1, 0}, {0, 0, -1}},
};

static void to_face(const float *b, int k, const float *p, float *o)
{
    float d[3] = {p[0] - b[0], p[1] - b[1], p[2] - b[2]};
    for (int i = 0; i < 3; i++) o[i] = F[k][i][0] * d[0] + F[k][i][1] * d[1] + F[k][i][2] * d[2];
}

/* screen triangle with per-vertex w = 1/z: max-depth raster at pixel centres */
static void raster(float *zb, const float *a, const float *b, const float *c)
{
    float x0 = fminf(a[0], fminf(b[0], c[0])), x1 = fmaxf(a[0], fmaxf(b[0], c[0]));
    float y0 = fminf(a[1], fminf(b[1], c[1])), y1 = fmaxf(a[1], fmaxf(b[1], c[1]));
    int i0 = (int) fmaxf(0, ceilf(x0 - 0.5f)), i1 = (int) fminf(N - 1, floorf(x1 - 0.5f));
    int j0 = (int) fmaxf(0, ceilf(y0 - 0.5f)), j1 = (int) fminf(N - 1, floorf(y1 - 0.5f));
    float area = (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]);
    if (fabsf(area) < 1e-12f) return;
    float ia = 1.0f / area;
    for (int j = j0; j <= j1; j++) {
        float py = j + 0.5f;
        for (int i = i0; i <= i1; i++) {
            float px = i + 0.5f;
            float u = ((b[0] - px) * (c[1] - py) - (b[1] - py) * (c[0] - px)) * ia;
            float v = ((c[0] - px) * (a[1] - py) - (c[1] - py) * (a[0] - px)) * ia;
            float w = 1.0f - u - v;
            if (u < 0 || v < 0 || w < 0) continue;
            float z = u * a[2] + v * b[2] + w * c[2];
            if (z > zb[j * N + i]) zb[j * N + i] = z;
        }
    }
}

static void proj(const float *v, float *s)
{
    float iz = 1.0f / v[2];
    s[0] = (v[0] * iz * 0.5f + 0.5f) * N;
    s[1] = (v[1] * iz * 0.5f + 0.5f) * N;
    s[2] = iz;
}

static void occluder(float *zb, const float *base, int k, const float *t)
{
    float v[3][3];
    int behind = 0;
    for (int i = 0; i < 3; i++) {
        to_face(base, k, t + 3 * i, v[i]);
        behind += v[i][2] < NEAR;
    }
    if (behind == 3) return;
    for (int ax = 0; ax < 2; ax++) {               /* all outside one side plane */
        if (v[0][ax] > v[0][2] && v[1][ax] > v[1][2] && v[2][ax] > v[2][2]) return;
        if (v[0][ax] < -v[0][2] && v[1][ax] < -v[1][2] && v[2][ax] < -v[2][2]) return;
    }
    float poly[4][3];
    int n = 0;
    for (int i = 0; i < 3; i++) {                  /* clip against z >= NEAR */
        const float *p = v[i], *q = v[(i + 1) % 3];
        if (p[2] >= NEAR) memcpy(poly[n++], p, sizeof poly[0]);
        if ((p[2] >= NEAR) != (q[2] >= NEAR)) {
            float s = (NEAR - p[2]) / (q[2] - p[2]);
            for (int c = 0; c < 3; c++) poly[n][c] = p[c] + (q[c] - p[c]) * s;
            n++;
        }
    }
    float s[4][3];
    for (int i = 0; i < n; i++) proj(poly[i], s[i]);
    for (int i = 1; i + 1 < n; i++) raster(zb, s[0], s[i], s[i + 1]);
}

/* 1: box visible in face k. The faces' axes are world axes (signs swapped), so the box stays axis-aligned in face
 * space: split its depth range into slabs (each twice as deep as the last); a slab covers at most the screen
 * rectangle of x / z and y / z over its corners and is nowhere nearer than its front, 1 / z0. */
static int box_vis(const float *zb, const float *base, int k, const float *bx)
{
    float a[3], b[3], lo[3], hi[3];
    float p0[3] = {bx[0], bx[1], bx[2]}, p1[3] = {bx[3], bx[4], bx[5]};
    to_face(base, k, p0, a);
    to_face(base, k, p1, b);
    for (int c = 0; c < 3; c++) { lo[c] = fminf(a[c], b[c]); hi[c] = fmaxf(a[c], b[c]); }
    if (hi[2] < NEAR) return 0;
    for (float z0 = fmaxf(lo[2], NEAR); z0 < hi[2];) {
        float z1 = fminf(hi[2], z0 * 2.0f);
        float x0 = fminf(lo[0] / z0, lo[0] / z1), x1 = fmaxf(hi[0] / z0, hi[0] / z1);
        float y0 = fminf(lo[1] / z0, lo[1] / z1), y1 = fmaxf(hi[1] / z0, hi[1] / z1);
        float w = 1.0f / z0;
        z0 = z1;
        if (x1 < -1 || x0 > 1 || y1 < -1 || y0 > 1) continue;
        int i0 = (int) floorf((x0 * 0.5f + 0.5f) * N) - 1, i1 = (int) floorf((x1 * 0.5f + 0.5f) * N) + 1;
        int j0 = (int) floorf((y0 * 0.5f + 0.5f) * N) - 1, j1 = (int) floorf((y1 * 0.5f + 0.5f) * N) + 1;
        if (i0 < 0) i0 = 0;
        if (j0 < 0) j0 = 0;
        if (i1 >= N) i1 = N - 1;
        if (j1 >= N) j1 = N - 1;
        for (int j = j0; j <= j1; j++)
            for (int i = i0; i <= i1; i++)
                if (zb[j * N + i] < w) return 1;
    }
    return 0;
}

static void *worker(void *arg)
{
    (void) arg;
    float *zb = malloc(sizeof(float) * N * N);
    for (;;) {
        pthread_mutex_lock(&lk);
        int vw = next_view++;
        pthread_mutex_unlock(&lk);
        if (vw >= nview) break;
        unsigned char *bits = out + (size_t) vw * bytes_per_view;
        for (int s = 0; s < nsamp[vw]; s++) {
            const float *base = samp[vw] + 3 * s;
            for (int b = 0; b < nbox; b++) {       /* sample inside a box */
                const float *bx = box + 6 * b;
                if (base[0] >= bx[0] && base[0] <= bx[3] && base[1] >= bx[1] && base[1] <= bx[4] && base[2] >= bx[2] && base[2] <= bx[5])
                    bits[b >> 3] |= 1 << (b & 7);
            }
            for (int k = 0; k < 6; k++) {
                memset(zb, 0, sizeof(float) * N * N);
                for (int t = 0; t < ntri; t++) occluder(zb, base, k, tri + 9 * t);
                for (int b = 0; b < nbox; b++)
                    if (!(bits[b >> 3] & 1 << (b & 7)) && box_vis(zb, base, k, box + 6 * b)) bits[b >> 3] |= 1 << (b & 7);
            }
        }
    }
    free(zb);
    return 0;
}

static void rd(void *p, size_t n, FILE *f)
{
    if (fread(p, 1, n, f) != n) { fprintf(stderr, "pvsrast: input cut short\n"); exit(1); }
}

int main(int argc, char **argv)
{
    if (argc != 3) { fprintf(stderr, "usage: pvsrast IN.bin OUT.bin\n"); return 2; }
    FILE *f = fopen(argv[1], "rb");
    if (!f) { perror(argv[1]); return 1; }
    unsigned magic;
    rd(&magic, 4, f);
    if (magic != 0x31525650) { fprintf(stderr, "pvsrast: not a PVR1 file\n"); return 1; }
    rd(&N, 4, f);
    rd(&ntri, 4, f);
    tri = malloc(sizeof(float) * 9 * (ntri + 1));
    rd(tri, sizeof(float) * 9 * ntri, f);
    rd(&nbox, 4, f);
    box = malloc(sizeof(float) * 6 * (nbox + 1));
    rd(box, sizeof(float) * 6 * nbox, f);
    rd(&nview, 4, f);
    nsamp = malloc(sizeof(int) * (nview + 1));
    samp = malloc(sizeof(float*) * (nview + 1));
    for (int v = 0; v < nview; v++) {
        rd(&nsamp[v], 4, f);
        samp[v] = malloc(sizeof(float) * 3 * (nsamp[v] + 1));
        rd(samp[v], sizeof(float) * 3 * nsamp[v], f);
    }
    fclose(f);
    bytes_per_view = (nbox + 7) / 8;
    out = calloc((size_t) nview, bytes_per_view);
    int nt = (int) sysconf(_SC_NPROCESSORS_ONLN);
    if (nt < 1) nt = 1;
    pthread_t th[64];
    if (nt > 64) nt = 64;
    for (int i = 0; i < nt; i++) pthread_create(&th[i], 0, worker, 0);
    for (int i = 0; i < nt; i++) pthread_join(th[i], 0);
    f = fopen(argv[2], "wb");
    if (!f || fwrite(out, bytes_per_view, nview, f) != (size_t) nview) { perror(argv[2]); return 1; }
    fclose(f);
    return 0;
}
