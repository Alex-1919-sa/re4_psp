/* sndconv: GameCube DSP-ADPCM sample records -> PSP PS-ADPCM (VAG) frames, offline. Host tool only (not in EBOOT).
 *
 * usage: sndconv OUT.vag < PACK > LINES
 *   PACK (little-endian): u32 nrec, then per record:
 *     u32 rate, u32 nsamples, u32 nbytes, u32 loop_start, u32 loop_len (loop_start 0xFFFFFFFF = no loop),
 *     s16 coef[16] (DSP coefficient pairs, a[i][0], a[i][1] by i), s16 yn1, s16 yn2 (start history),
 *     u8 data[nbytes] (DSP frames of 8 bytes: header, 7 bytes of nibbles, high nibble first)
 *   OUT.vag: the VAG frames of all records, back to back (16 bytes per 28 samples).
 *   LINES (stdout), one per record: "vag_off vag_bytes loop_start_frame loop_end_frame snr_db_x100"
 *     loop frames are -1 for no loop. snr_db_x100 = 100 * SNR of the VAG decode vs the DSP decode.
 *
 * DSP decode:  v = ((n << scale) << 11) + c0*y1 + c1*y2; y = clamp16((v + 1024) >> 11)  (scale = hdr & 15,
 *              coefficient pair = hdr >> 4).
 * VAG decode:  p = (c0[f]*s1 + c1[f]*s2 + 32) >> 6; y = clamp16(p + (n << (12 - shift)))  (shift = hdr & 15,
 *              filter = hdr >> 4, nibbles low first). Filters: (0,0) (60,0) (115,-52) (98,-55) (122,-60) / 64.
 * Flags: 0x00 normal, 0x04 loop start frame, 0x03 loop end frame (end and repeat), 0x01 end (no loop).
 * Loops: start frame = loop_start / 28 (rounded down, shortcut: the loop body starts up to 27 samples early,
 *        upgrade: encode loop start at an exact sample only with an extra frame), end frame = ceil(end / 28) - 1.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

static int clamp16(int64_t v) { return v > 32767 ? 32767 : v < -32768 ? -32768 : (int)v; }
static int sign4(int n) { return (n ^ 8) - 8; }

static uint32_t rd32(FILE *f) { uint8_t b[4]; if (fread(b, 1, 4, f) != 4) { fprintf(stderr, "short pack\n"); exit(1); }
    return b[0] | (b[1] << 8) | (b[2] << 16) | ((uint32_t)b[3] << 24); }
static int16_t rd16(FILE *f) { uint8_t b[2]; if (fread(b, 1, 2, f) != 2) { fprintf(stderr, "short pack\n"); exit(1); }
    return (int16_t)(b[0] | (b[1] << 8)); }

/* DSP-ADPCM decode of nsamples from data (nbytes), returns decoded samples in out */
static void dsp_decode(const uint8_t *data, uint32_t nbytes, const int16_t *coef, int y1, int y2,
                       int16_t *out, uint32_t nsamples)
{
    uint32_t i = 0;
    for (uint32_t f = 0; i < nsamples && f * 8 < nbytes; f++) {
        const uint8_t *fr = data + f * 8;
        int scale = fr[0] & 15, ci = fr[0] >> 4;
        int c0 = coef[ci * 2], c1 = coef[ci * 2 + 1];
        for (int k = 0; k < 14 && i < nsamples; k++, i++) {
            int nib = (k & 1) ? (fr[1 + k / 2] & 15) : (fr[1 + k / 2] >> 4);
            int64_t v = ((int64_t)sign4(nib) << scale) << 11;
            v += (int64_t)c0 * y1 + (int64_t)c1 * y2;
            int y = clamp16((v + 1024) >> 11);
            out[i] = (int16_t)y;
            y2 = y1; y1 = y;
        }
    }
}

static const int VF0[5] = {0, 60, 115, 98, 122};
static const int VF1[5] = {0, 0, -52, -55, -60};

/* VAG decode of nframes frames (16 bytes each) -> out (28 per frame) */
static void vag_decode(const uint8_t *vag, uint32_t nframes, int16_t *out)
{
    int s1 = 0, s2 = 0;
    for (uint32_t f = 0; f < nframes; f++) {
        const uint8_t *fr = vag + f * 16;
        int shift = fr[0] & 15, filt = fr[0] >> 4;
        for (int k = 0; k < 28; k++) {
            int nib = (k & 1) ? (fr[2 + k / 2] >> 4) : (fr[2 + k / 2] & 15);
            int p = (VF0[filt] * s1 + VF1[filt] * s2 + 32) >> 6;
            int y = clamp16(p + ((int64_t)sign4(nib) * (1 << (12 - shift))));
            out[f * 28 + k] = (int16_t)y;
            s2 = s1; s1 = y;
        }
    }
}

/* encode one 28-sample frame: best filter/shift by squared error, history s1/s2 updated */
static void vag_encode_frame(const int16_t *x, int *s1, int *s2, uint8_t *fr, int flag)
{
    double best = 1e300; int bf = 0, bs = 0; uint8_t bn[28];
    for (int f = 0; f < 5; f++) {
        for (int s = 0; s <= 12; s++) {
            int a1 = *s1, a2 = *s2; double err = 0; uint8_t n[28];
            int step = 1 << (12 - s);
            for (int k = 0; k < 28; k++) {
                int p = (VF0[f] * a1 + VF1[f] * a2 + 32) >> 6;
                int q = (int)lround((double)(x[k] - p) / step);
                if (q > 7) q = 7;
                if (q < -8) q = -8;
                int y = clamp16(p + (int64_t)q * step);
                double d = (double)x[k] - y; err += d * d;
                n[k] = (uint8_t)(q & 15);
                a2 = a1; a1 = y;
            }
            if (err < best) { best = err; bf = f; bs = s; memcpy(bn, n, 28); }
        }
    }
    /* run the chosen model over the frame to set the history for the next frame */
    fr[0] = (uint8_t)((bf << 4) | bs);
    fr[1] = (uint8_t)flag;
    for (int k = 0; k < 28; k += 2) fr[2 + k / 2] = (uint8_t)(bn[k] | (bn[k + 1] << 4));
    {
        int a1 = *s1, a2 = *s2;
        for (int k = 0; k < 28; k++) {
            int p = (VF0[bf] * a1 + VF1[bf] * a2 + 32) >> 6;
            int y = clamp16(p + (int64_t)sign4(bn[k]) * (1 << (12 - bs)));
            a2 = a1; a1 = y;
        }
        *s1 = a1; *s2 = a2;
    }
}

/* --stream OUT.wav < SPACK: one GameCube DSP-ADPCM music stream -> 16-bit PCM WAV at the stream rate (host only).
 *   SPACK (little-endian): u32 rate, u32 nch (1 or 2), u32 nsamples (per channel), u32 nbytes (raw file bytes of the
 *     stream, a multiple of 0x8000, zero padded by the caller), s16 coef[2][16] (per channel), s16 yn1[2], s16 yn2[2],
 *     u8 raw[nbytes]. Stereo raw is 0x8000-byte chunks: first 0x4000 bytes = left channel, next 0x4000 = right
 *     (snd_str2.cpp: buff_size 0x4000 per channel). Mono is one contiguous channel. */
static void put32(uint8_t *p, uint32_t v) { p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24; }
static void put16(uint8_t *p, uint16_t v) { p[0] = v; p[1] = v >> 8; }

static int stream_main(const char *path)
{
    uint32_t rate = rd32(stdin), nch = rd32(stdin), ns = rd32(stdin), nb = rd32(stdin);
    int16_t coef[2][16], yn1[2], yn2[2];
    if (nch < 1 || nch > 2 || nb % 0x8000) { fprintf(stderr, "stream: bad header\n"); return 1; }
    for (int c = 0; c < 2; c++) for (int i = 0; i < 16; i++) coef[c][i] = rd16(stdin);
    for (int c = 0; c < 2; c++) { yn1[c] = rd16(stdin); }
    for (int c = 0; c < 2; c++) { yn2[c] = rd16(stdin); }
    uint8_t *raw = malloc(nb ? nb : 1);
    if (fread(raw, 1, nb, stdin) != nb) { fprintf(stderr, "stream: short data\n"); return 1; }
    uint32_t per = nb / nch;                       /* bytes per channel */
    uint8_t *chb[2] = { malloc(per), malloc(per) };
    if (nch == 1) memcpy(chb[0], raw, nb);
    else for (uint32_t k = 0; k < nb / 0x8000; k++) {
        memcpy(chb[0] + k * 0x4000, raw + k * 0x8000, 0x4000);
        memcpy(chb[1] + k * 0x4000, raw + k * 0x8000 + 0x4000, 0x4000);
    }
    int16_t *pcm[2] = { calloc(ns + 1, 2), calloc(ns + 1, 2) };
    for (uint32_t c = 0; c < nch; c++) dsp_decode(chb[c], per, coef[c], yn1[c], yn2[c], pcm[c], ns);
    FILE *out = fopen(path, "wb");
    if (!out) { perror(path); return 1; }
    uint32_t dbytes = ns * nch * 2;
    uint8_t hdr[44];
    memcpy(hdr, "RIFF", 4); put32(hdr + 4, 36 + dbytes); memcpy(hdr + 8, "WAVEfmt ", 8);
    put32(hdr + 16, 16); put16(hdr + 20, 1); put16(hdr + 22, nch); put32(hdr + 24, rate);
    put32(hdr + 28, rate * nch * 2); put16(hdr + 32, nch * 2); put16(hdr + 34, 16);
    memcpy(hdr + 36, "data", 4); put32(hdr + 40, dbytes);
    fwrite(hdr, 1, 44, out);
    uint8_t *ob = malloc(dbytes ? dbytes : 1);
    for (uint32_t i = 0; i < ns; i++)
        for (uint32_t c = 0; c < nch; c++) put16(ob + (i * nch + c) * 2, (uint16_t)pcm[c][i]);
    fwrite(ob, 1, dbytes, out);
    fclose(out);
    free(ob); free(raw); free(chb[0]); free(chb[1]); free(pcm[0]); free(pcm[1]);
    return 0;
}

/* --vgs OUT.vgs LOOP_START LOOP_END PCM < /dev/null (2026-11-27): one music stream -> VAG for the PSP's ATRAC-free path
 * (mus.c). PCM = raw 16-bit stereo interleaved at 44.1 kHz (sndconv.py: --stream, then ffmpeg; no resampling on the PSP).
 * LOOP_START 4294967295 = no loop; LOOP_END exclusive; both in 44.1 kHz samples. Format (little-endian):
 *   0 "RE4V", 4 u32 rate (44100), 8 u32 samples per channel, 12 u32 loop start, 16 u32 loop end, 20 u32 frames per channel,
 *   24 s16 s1[2], s2[2]: the decoder history before the frame holding the loop start (L, R), 32..63 zero;
 *   64: blocks of 128 frames per channel (3584 samples): left 2048 bytes, then right 2048 bytes. Frame flags are 0.
 * A loop jump decodes from frame loop_start / 28 with that history and drops loop_start % 28 samples: the same samples
 * as playing straight through (exact seam). stdout: "frames N snr_db_x100 L R". */
static int vgs_main(const char *path, uint32_t ls, uint32_t le, const char *pcm_path)
{
    FILE *in = fopen(pcm_path, "rb");
    if (!in) { perror(pcm_path); return 1; }
    fseek(in, 0, SEEK_END);
    uint32_t rate = 44100, ns = (uint32_t)(ftell(in) / 4), nfr = (ns + 27) / 28, nblk = (nfr + 127) / 128;
    fseek(in, 0, SEEK_SET);
    int16_t *il = malloc((size_t)ns * 4 + 4);
    if (fread(il, 4, ns, in) != ns) { fprintf(stderr, "vgs: short pcm\n"); return 1; }
    fclose(in);
    int16_t *pcm[2] = { calloc(nblk * 3584, 2), calloc(nblk * 3584, 2) };
    for (uint32_t i = 0; i < ns; i++) { pcm[0][i] = il[2 * i]; pcm[1][i] = il[2 * i + 1]; }
    free(il);
    uint8_t *vag[2] = { calloc(nblk * 2048, 1), calloc(nblk * 2048, 1) };
    int16_t hist[2][2] = {{0, 0}, {0, 0}};
    uint32_t lf = ls < ns ? ls / 28 : 0xFFFFFFFFu;
    double snr[2];
    for (int c = 0; c < 2; c++) {
        int s1 = 0, s2 = 0;
        for (uint32_t f = 0; f < nblk * 128; f++) {
            if (f == lf) { hist[c][0] = (int16_t)s1; hist[c][1] = (int16_t)s2; }
            vag_encode_frame(pcm[c] + f * 28, &s1, &s2, vag[c] + f * 16, 0);
        }
        int16_t *chk = malloc(nblk * 3584 * 2);
        vag_decode(vag[c], nblk * 128, chk);
        double e = 0, p = 0;
        for (uint32_t i = 0; i < ns; i++) { double d = (double)pcm[c][i] - chk[i]; e += d * d; p += (double)pcm[c][i] * pcm[c][i]; }
        snr[c] = e > 0 ? 10 * log10(p / e) : 99;
        free(chk);
    }
    FILE *out = fopen(path, "wb");
    if (!out) { perror(path); return 1; }
    uint8_t h[64] = {0};
    memcpy(h, "RE4V", 4); put32(h + 4, rate); put32(h + 8, ns); put32(h + 12, ls); put32(h + 16, le); put32(h + 20, nfr);
    for (int c = 0; c < 2; c++) { put16(h + 24 + 2 * c, (uint16_t)hist[c][0]); put16(h + 28 + 2 * c, (uint16_t)hist[c][1]); }
    fwrite(h, 1, 64, out);
    for (uint32_t b = 0; b < nblk; b++) { fwrite(vag[0] + b * 2048, 1, 2048, out); fwrite(vag[1] + b * 2048, 1, 2048, out); }
    fclose(out);
    printf("frames %u snr_db_x100 %d %d\n", nfr, (int)(snr[0] * 100), (int)(snr[1] * 100));
    free(pcm[0]); free(pcm[1]); free(vag[0]); free(vag[1]);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc == 6 && strcmp(argv[1], "--vgs") == 0) return vgs_main(argv[2], (uint32_t)strtoul(argv[3], 0, 10), (uint32_t)strtoul(argv[4], 0, 10), argv[5]);
    if (argc == 3 && strcmp(argv[1], "--stream") == 0) return stream_main(argv[2]);
    if (argc != 2) { fprintf(stderr, "usage: sndconv OUT.vag < PACK > LINES | sndconv --stream OUT.wav < SPACK\n"); return 2; }
    FILE *out = fopen(argv[1], "wb");
    if (!out) { perror(argv[1]); return 1; }
    uint32_t nrec = rd32(stdin);
    uint32_t vag_off = 0;
    for (uint32_t r = 0; r < nrec; r++) {
        uint32_t rate = rd32(stdin), ns = rd32(stdin), nb = rd32(stdin);
        uint32_t ls = rd32(stdin), ll = rd32(stdin);
        int16_t coef[16];
        for (int i = 0; i < 16; i++) coef[i] = rd16(stdin);
        int y1 = rd16(stdin), y2 = rd16(stdin);
        (void)rate;
        uint8_t *data = malloc(nb ? nb : 1);
        if (fread(data, 1, nb, stdin) != nb) { fprintf(stderr, "short data\n"); return 1; }
        int16_t *pcm = malloc(sizeof(int16_t) * (ns + 28));
        dsp_decode(data, nb, coef, y1, y2, pcm, ns);
        free(data);

        int hasloop = ls != 0xFFFFFFFFu && ll > 0 && ls < ns;
        uint32_t end = hasloop ? ls + ll : ns;
        if (end > ns) end = ns;
        uint32_t nfr = (end + 27) / 28;                 /* frames to encode (loop: up to the loop end) */
        int16_t *pad = calloc((size_t)nfr * 28, sizeof(int16_t));
        memcpy(pad, pcm, sizeof(int16_t) * (end < ns ? end : ns));
        uint8_t *vag = malloc((size_t)nfr * 16);
        int s1 = 0, s2 = 0;
        int lsf = hasloop ? (int)(ls / 28) : -1;
        int lef = (int)nfr - 1;
        for (uint32_t f = 0; f < nfr; f++) {
            int flag = 0;
            if (!hasloop) { if (f == (uint32_t)lef) flag = 0x01; }
            else {
                if ((int)f == lsf) flag |= 0x04;
                if ((int)f == lef) flag |= 0x03;
            }
            vag_encode_frame(pad + f * 28, &s1, &s2, vag + f * 16, flag);
        }
        /* SNR of the VAG decode against the DSP decode, over the encoded span */
        int16_t *back = malloc(sizeof(int16_t) * (size_t)nfr * 28);
        vag_decode(vag, nfr, back);
        double num = 0, den = 0;
        for (uint32_t i = 0; i < end; i++) { double a = pcm[i], d = a - back[i]; num += a * a; den += d * d; }
        double snr = den > 0 ? 10.0 * log10(num / den) : 99.0;
        if (num == 0) snr = 0.0;
        fwrite(vag, 1, (size_t)nfr * 16, out);
        printf("%u %u %d %d %d\n", vag_off, nfr * 16, hasloop ? lsf : -1, hasloop ? lef : -1, (int)lround(snr * 100));
        vag_off += nfr * 16;
        free(vag); free(pad); free(back); free(pcm);
    }
    fclose(out);
    return 0;
}
