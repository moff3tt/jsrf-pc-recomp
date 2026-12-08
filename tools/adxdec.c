/*
 * adxdec: offline CRI ADX (v3, encoding 3, 4-bit) decoder for the music-pack work.
 *
 *   adxdec <in.adx> [out.wav]
 *
 * Prints one line: key=value pairs (channels, rate, samples, loop, peak, rms).
 * With out.wav, writes 16-bit PCM exactly as the game's decoder produces it
 * (same predictor, history starts at 0, the same 12-bit coefficient rounding).
 * Build: tools/build_adxdec.cmd (needs Visual Studio's cl).
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
static uint32_t be16(const uint8_t *p) { return p[0] << 8 | p[1]; }
static void le32(uint8_t *p, uint32_t v) { p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24; }

int main(int argc, char **argv)
{
    if (argc < 2) { fprintf(stderr, "usage: adxdec in.adx [out.wav]\n"); return 2; }
    FILE *f = fopen(argv[1], "rb");
    if (!f) { perror(argv[1]); return 1; }
    fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *buf = malloc(sz);
    if (fread(buf, 1, sz, f) != (size_t)sz) { fprintf(stderr, "short read\n"); return 1; }
    fclose(f);
    if (sz < 0x30 || buf[0] != 0x80 || buf[1] != 0) { fprintf(stderr, "not ADX\n"); return 1; }

    uint32_t data = be16(buf + 2) + 4;
    int enc = buf[4], bsz = buf[5], depth = buf[6], ch = buf[7];
    uint32_t rate = be32(buf + 8), total = be32(buf + 12), cutoff = be16(buf + 16);
    int ver = buf[18];
    uint32_t loop_en = 0, ls = 0, lb = 0, le = 0, leb = 0;
    if (ver == 3 && data >= 0x38) { loop_en = be32(buf + 0x18); ls = be32(buf + 0x1C); lb = be32(buf + 0x20); le = be32(buf + 0x24); leb = be32(buf + 0x28); }
    if (enc != 3 || bsz != 18 || depth != 4 || ch < 1 || ch > 2) { fprintf(stderr, "unsupported enc=%d bsz=%d depth=%d ch=%d\n", enc, bsz, depth, ch); return 1; }

    double a = (double)cutoff / rate, b = M_SQRT2 - cos(2 * M_PI * a), k = M_SQRT2 - 1, c = (b - sqrt((b + k) * (b - k))) / k;
    int c1 = (int)floor(c * 8192), c2 = (int)floor(-c * c * 4096);

    int16_t *pcm = calloc((size_t)total * ch, 2);
    size_t nblk = (sz - data) / (bsz * ch);
    uint32_t done = 0;
    int hist[2][2] = {{0, 0}, {0, 0}};
    for (size_t k = 0; k < nblk && done < total; k++) {
        for (int x = 0; x < ch; x++) {
            const uint8_t *p = buf + data + (k * ch + x) * bsz;
            uint32_t sc = be16(p);
            if (sc & 0x8000) goto end;
            int scale = (int)(sc & 0x1FFF) + 1;   /* top bits: encryption/end flags */
            for (int i = 0; i < 32 && done + i < total; i++) {
                int n = (p[2 + i / 2] >> (i & 1 ? 0 : 4)) & 15;
                if (n & 8) n -= 16;
                int v = n * scale + ((c1 * hist[x][0] + c2 * hist[x][1]) >> 12);
                if (v > 32767) v = 32767; else if (v < -32768) v = -32768;
                hist[x][1] = hist[x][0]; hist[x][0] = v;
                pcm[(size_t)(done + i) * ch + x] = (int16_t)v;
            }
        }
        done += 32;
    }
end:;
    if (done > total) done = total;
    double ss = 0; int peak = 0;
    for (size_t i = 0; i < (size_t)done * ch; i++) { int v = abs(pcm[i]); if (v > peak) peak = v; ss += (double)pcm[i] * pcm[i]; }
    printf("file=%s ch=%d rate=%u samples=%u decoded=%u secs=%.2f loop=%u loop_start=%u loop_end=%u cutoff=%u peak=%d rms=%.1f\n",
           argv[1], ch, rate, total, done, (double)total / rate, loop_en, ls, le, cutoff, peak,
           done ? sqrt(ss / ((double)done * ch)) : 0.0);

    if (argc > 2) {
        FILE *o = fopen(argv[2], "wb");
        if (!o) { perror(argv[2]); return 1; }
        uint8_t h[44] = "RIFF....WAVEfmt \x10\0\0\0\1\0\2\0....\0\0\0\0\4\0\x10\0data....";
        uint32_t bytes = done * ch * 2;
        le32(h + 4, 36 + bytes); h[22] = (uint8_t)ch; le32(h + 24, rate); le32(h + 28, rate * ch * 2);
        h[32] = (uint8_t)(ch * 2); le32(h + 40, bytes);
        fwrite(h, 1, 44, o); fwrite(pcm, 1, bytes, o); fclose(o);
    }
    return 0;
}
