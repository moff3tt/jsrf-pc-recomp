/*
 * jsrf_recomp.exe --extract-textures <dir> [--check <dump dir>]
 *
 * Writes every texture in JSRF's game files as a PNG named for texture packs
 * (xboxrecomp src/video/tex_pack.h): <dir>/<source file>/<w>x<h>_<key>.png.
 * Upscale them, keep the _<key> ending, and the files work as a pack without
 * playing the game to dump them.
 *
 * Texture header (32 bytes), wherever it is: u32 id, 4 x u32 0, u32 width
 * (square), u32 format, u32 mip levels (0: one); then the texels as the
 * NV2A reads them (swizzled or DXT), level 0 first. Format: low byte 5 or 6;
 * 0x100 / 0x500 compressed (0x500 with a mip chain), 0x10000 uncompressed.
 * Most files hold textures as items of "MULT"/"NORM" lists, but the level
 * files (Stage/Stg10_00.dat ...) embed them in their geometry, at offsets
 * only 2-byte aligned, so the files are scanned for the header (scan_file).
 *
 * The NV2A colour format each becomes is what the title hands its Direct3D;
 * --check <dump dir> tries every candidate against a RECOMP_GPU_TEX_DUMP
 * folder and reports which one reproduces the keys the game drew.
 *
 * Decoding goes through the back end's own decoder (guest memory at a
 * scratch address), so the pixels, and the keys, are the ones the renderer
 * sees. The graffiti sheets (Mark/PRESS/*.JTX) are bare DXT3 images, read
 * whole (jtx_sheet). Textures the game builds or changes at run time
 * (graffiti you make, movies, render targets) are not in the files: dump
 * those while playing.
 */
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <xbox/xboxrecomp.h>
#include "kernel/nv2a_backend.h"
#include "video/tex_pack.h"

extern ptrdiff_t xbox_GetMemoryOffset(void);

/* 48 MB into the 64 MB contiguous window: free, as the game never starts. */
#define SCRATCH_VA 0x83000000u
#define SCRATCH_MAX (8u << 20)

/* ── Format candidates ─────────────────────────────────────────────────── */

typedef struct {
    uint32_t file_fmt;                  /* low byte | 0x10000 flag */
    uint32_t bits;                      /* per texel */
    uint32_t dxt;                       /* block bytes, 0: not DXT */
    uint32_t cand[4];                   /* NV2A colour formats, best first */
    int ncand;
    uint32_t hits[4], tried;
} Fmt;

static Fmt s_fmts[] = {
    /* Checked against 155 textures the attract demo drew (12-03): */
    { 0x00005,  4, 8,  { 0x0C },                   1 },  /* DXT1 (877 drawn) */
    { 0x00006,  8, 16, { 0x0E, 0x0F },             2 },  /* DXT3 (223) */
    { 0x10001, 16, 0,  { 0x03, 0x05, 0x02, 0x04 }, 4 },  /* X1R5G5B5 (38) */
    { 0x10006, 32, 0,  { 0x06, 0x07 },             2 },  /* A8R8G8B8 (18) */
    /* Not drawn in that run; best guesses: */
    { 0x10004, 16, 0,  { 0x04, 0x02, 0x03, 0x05 }, 4 },  /* A4R4G4B4? */
    { 0x10005, 32, 0,  { 0x07, 0x06 },             2 },  /* X8R8G8B8? */
};

static Fmt *find_fmt(uint32_t f)
{
    uint32_t key = (f & 0xFF) | (f & 0x10000);
    size_t i;
    if ((f & 0xFFFF0000u) && (f & 0xFFFF0000u) != 0x10000u)
        return NULL;
    if (!(f & 0x10000) && (f & 0xF00) != 0x100 && (f & 0xF00) != 0x500)
        return NULL;
    for (i = 0; i < sizeof s_fmts / sizeof s_fmts[0]; i++)
        if (s_fmts[i].file_fmt == key)
            return &s_fmts[i];
    return NULL;
}

static uint32_t level_bytes(const Fmt *f, uint32_t w)
{
    if (f->dxt) {
        uint32_t b = (w + 3) / 4;
        return b * b * f->dxt;
    }
    return w * w * f->bits / 8;
}

/* ── Keys to check against ─────────────────────────────────────────────── */

static uint64_t *s_check;
static size_t s_ncheck, s_check_cap;

static int cmp_u64(const void *a, const void *b)
{
    uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b;
    return x < y ? -1 : x > y;
}

static void load_check(const char *dir)
{
    char pat[MAX_PATH];
    WIN32_FIND_DATAA fd;
    HANDLE h;
    snprintf(pat, sizeof pat, "%s\\*.png", dir);
    if ((h = FindFirstFileA(pat, &fd)) == INVALID_HANDLE_VALUE)
        return;
    do {
        size_t n = strlen(fd.cFileName);
        if (n > 21) {
            uint64_t k = _strtoui64(fd.cFileName + n - 20, NULL, 16);
            if (s_ncheck == s_check_cap) {
                s_check_cap = s_check_cap ? s_check_cap * 2 : 1024;
                s_check = (uint64_t *)realloc(s_check, s_check_cap * sizeof *s_check);
            }
            s_check[s_ncheck++] = k;
        }
    } while (FindNextFileA(h, &fd));
    FindClose(h);
    qsort(s_check, s_ncheck, sizeof *s_check, cmp_u64);
}

static int in_check(uint64_t k)
{
    return s_ncheck && bsearch(&k, s_check, s_ncheck, sizeof k, cmp_u64) != NULL;
}

/* ── Output ────────────────────────────────────────────────────────────── */

static const char *s_out;
static FILE *s_index;
static uint64_t *s_written;
static size_t s_nwritten, s_written_cap;
static uint32_t s_textures, s_unique, s_failed, s_matched;


static int written(uint64_t k)
{
    size_t i;
    for (i = 0; i < s_nwritten; i++)
        if (s_written[i] == k)
            return 1;
    if (s_nwritten == s_written_cap) {
        s_written_cap = s_written_cap ? s_written_cap * 2 : 4096;
        s_written = (uint64_t *)realloc(s_written, s_written_cap * sizeof *s_written);
    }
    s_written[s_nwritten++] = k;
    return 0;
}

static void make_dirs(const char *path)
{
    char p[MAX_PATH];
    size_t i;
    snprintf(p, sizeof p, "%s", path);
    for (i = 1; p[i]; i++)
        if (p[i] == '\\' || p[i] == '/') {
            char c = p[i];
            p[i] = '\0';
            CreateDirectoryA(p, NULL);
            p[i] = c;
        }
    CreateDirectoryA(p, NULL);
}

/* Decodes `data` as NV2A colour format `color`; returns malloc'd pixels. */
static uint32_t *decode(const uint8_t *data, uint32_t bytes, uint32_t w, uint32_t color)
{
    uint8_t *mem = (uint8_t *)xbox_GetMemoryOffset();
    Nv2aTexture t;
    uint32_t *pix = (uint32_t *)malloc((size_t)w * w * 4);
    if (!pix || bytes > SCRATCH_MAX)
        return free(pix), (uint32_t *)NULL;
    memcpy(mem + SCRATCH_VA, data, bytes);
    memset(&t, 0, sizeof t);
    t.offset = SCRATCH_VA;
    t.width = t.height = w;
    t.color = color;
    t.levels = 1;
    t.addr_u = t.addr_v = 3;
    if (!nv2a_backend_decode_texture(&t, pix)) {
        free(pix);
        return NULL;
    }
    return pix;
}

/* The texture whose header is at d[a], if it is one; returns the bytes it
 * spans (header and every level), 0 if d[a] is not a texture header. */
static size_t texture(const char *rel, const uint8_t *d, size_t a, size_t avail)
{
    uint32_t id = *(const uint32_t *)(d + a), w = *(const uint32_t *)(d + a + 20);
    uint32_t ff = *(const uint32_t *)(d + a + 24), levels = *(const uint32_t *)(d + a + 28);
    const uint8_t *texels = d + a + 32;
    uint32_t need, l, lw, maxlv;
    Fmt *f = find_fmt(ff);
    uint32_t *pix = NULL, color = 0;
    uint64_t key = 0;
    int c, pick = 0;
    char path[MAX_PATH], dir[MAX_PATH], *dot;

    if (!f || w < 4 || w > 2048 || (w & (w - 1)))
        return 0;
    for (maxlv = 1, lw = w; lw > 1; lw /= 2)
        maxlv++;
    /* 0x500: a mip chain of 2..log2(w)+1 levels; otherwise one, as 0. */
    if ((ff & 0xF00) == 0x500 ? (levels < 2 || levels > maxlv) : levels > 1)
        return 0;
    for (need = 0, l = 0, lw = w; l < (levels ? levels : 1); l++, lw = lw > 1 ? lw / 2 : 1)
        need += level_bytes(f, lw);
    if (32 + (size_t)need > avail)
        return 0;
    s_textures++;
    /* With a check set: the first candidate whose key the game drew. */
    for (c = 0; c < f->ncand; c++) {
        uint32_t *p = decode(texels, level_bytes(f, w), w, f->cand[c]);
        uint64_t k;
        if (!p)
            continue;
        k = tex_pack_key(p, w, w);
        if (s_ncheck && in_check(k)) {
            f->hits[c]++;
            if (!pix || !pick) {
                free(pix);
                pix = p; key = k; color = f->cand[c]; pick = 1;
                continue;
            }
        }
        if (!pix) {
            pix = p; key = k; color = f->cand[c];
        } else {
            free(p);
        }
        if (!s_ncheck)
            break;
    }
    f->tried++;
    if (!pix) {
        s_failed++;
        return 32 + (size_t)need;
    }
    if (pick)
        s_matched++;
    snprintf(dir, sizeof dir, "%s\\%s", s_out, rel);
    if ((dot = strrchr(dir, '.')) != NULL && dot > strrchr(dir, '\\'))
        *dot = '\0';
    fprintf(s_index, "%016llX,%s,0x%zX,%08X,%u,0x%X,%u,0x%02X%s\n",
            (unsigned long long)key, rel, a, id, w, ff, levels, color, pick ? ",drawn" : "");
    if (!written(key)) {
        make_dirs(dir);
        snprintf(path, sizeof path, "%s\\%ux%u_%016llX.png", dir, w, w, (unsigned long long)key);
        if (tex_pack_save_png(path, pix, w, w))
            s_unique++;
    }
    free(pix);
    return 32 + (size_t)need;
}

/* Mark/PRESS/JSRF_TEXS_<n>.JTX and JSRF_TEXSx<n>.JTX: the graffiti sheets,
 * each a bare 1024x1024 DXT3 image (exactly 1 MB, no header). The game
 * draws every tag in the world from one of them, by story stage: the plain
 * sheets hold the crew's tags and the rival gangs' for that stage, the x
 * sheets the extra-large pieces. Several numbers share a sheet. */
#define JTX_W 1024u
#define JTX_BYTES (JTX_W * JTX_W)

static void jtx_sheet(const char *rel, const uint8_t *d, size_t len)
{
    char path[MAX_PATH], dir[MAX_PATH], *dot;
    uint32_t *pix;
    uint64_t key;

    if (len != JTX_BYTES)
        return;
    s_textures++;
    if ((pix = decode(d, JTX_BYTES, JTX_W, 0x0E)) == NULL) {
        s_failed++;
        return;
    }
    key = tex_pack_key(pix, JTX_W, JTX_W);
    if (s_ncheck && in_check(key))
        s_matched++;
    snprintf(dir, sizeof dir, "%s\\%s", s_out, rel);
    if ((dot = strrchr(dir, '.')) != NULL && dot > strrchr(dir, '\\'))
        *dot = '\0';
    fprintf(s_index, "%016llX,%s,0x0,00000000,%u,jtx,1,0x0E%s\n", (unsigned long long)key,
            rel, JTX_W, s_ncheck && in_check(key) ? ",drawn" : "");
    if (!written(key)) {
        make_dirs(dir);
        snprintf(path, sizeof path, "%s\\%ux%u_%016llX.png", dir, JTX_W, JTX_W,
                 (unsigned long long)key);
        if (tex_pack_save_png(path, pix, JTX_W, JTX_W))
            s_unique++;
    }
    free(pix);
}

/* Every texture header in a file. JSRF keeps textures in NORM/MULT item
 * lists in most files, but a stage's level files (Stg10_00.dat ...) embed
 * them in their geometry data, at offsets only 2-byte aligned, so the scan
 * goes by signature: an id, 16 zero bytes, a power-of-two width, a known
 * format, a mip count that fits it, and the data inside the file. */
static void scan_file(const char *rel, const uint8_t *d, size_t len)
{
    size_t a = 0, n;
    while (a + 32 <= len) {
        const uint8_t *h = d + a + 4;
        if (!(h[0] | h[1] | h[2] | h[3] | h[4] | h[5] | h[6] | h[7]
              | h[8] | h[9] | h[10] | h[11] | h[12] | h[13] | h[14] | h[15])
            && (n = texture(rel, d, a, len - a)) != 0) {
            a += n;
            continue;
        }
        a++;
    }
}

static void scan(const char *root, const char *rel)
{
    char pat[MAX_PATH], sub[MAX_PATH], full[MAX_PATH];
    WIN32_FIND_DATAA fd;
    HANDLE h;
    snprintf(pat, sizeof pat, "%s\\%s%s*", root, rel, *rel ? "\\" : "");
    if ((h = FindFirstFileA(pat, &fd)) == INVALID_HANDLE_VALUE)
        return;
    do {
        const char *x;
        if (fd.cFileName[0] == '.')
            continue;
        snprintf(sub, sizeof sub, "%s%s%s", rel, *rel ? "\\" : "", fd.cFileName);
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            scan(root, sub);
            continue;
        }
        x = strrchr(fd.cFileName, '.');
        if (!x || (_stricmp(x, ".dat") && _stricmp(x, ".bin") && _stricmp(x, ".jtx")))
            continue;
        snprintf(full, sizeof full, "%s\\%s", root, sub);
        {
            FILE *f = fopen(full, "rb");
            uint8_t *d;
            long len;
            if (!f)
                continue;
            fseek(f, 0, SEEK_END);
            len = ftell(f);
            fseek(f, 0, SEEK_SET);
            if (len > 0 && (d = (uint8_t *)malloc((size_t)len)) != NULL) {
                if (fread(d, 1, (size_t)len, f) == (size_t)len) {
                    if (!_stricmp(x, ".jtx"))
                        jtx_sheet(sub, d, (size_t)len);
                    else
                        scan_file(sub, d, (size_t)len);
                }
                free(d);
            }
            fclose(f);
        }
    } while (FindNextFileA(h, &fd));
    FindClose(h);
}

int jsrf_extract_textures(const char *out, const char *check)
{
    char idx[MAX_PATH];
    size_t i;
    int c;

    s_out = out;
    make_dirs(out);
    snprintf(idx, sizeof idx, "%s\\index.csv", out);
    if ((s_index = fopen(idx, "w")) == NULL) {
        fprintf(stderr, "cannot write %s\n", idx);
        return 1;
    }
    fprintf(s_index, "key,file,offset,id,size,file_format,levels,nv2a_format,drawn\n");
    if (check) {
        load_check(check);
        printf("checking against %zu dumped textures in %s\n", s_ncheck, check);
    }
    scan("game\\Media", "");
    fclose(s_index);
    printf("%u textures, %u unique written to %s (%u undecodable)\n",
           s_textures, s_unique, out, s_failed);
    if (check) {
        size_t found = 0;
        printf("%u of them have a key the game drew\n", s_matched);
        for (i = 0; i < sizeof s_fmts / sizeof s_fmts[0]; i++) {
            printf("  file format 0x%05X: %u textures;", s_fmts[i].file_fmt, s_fmts[i].tried);
            for (c = 0; c < s_fmts[i].ncand; c++)
                printf(" nv2a 0x%02X matched %u;", s_fmts[i].cand[c], s_fmts[i].hits[c]);
            printf("\n");
        }
        for (i = 0; i < s_ncheck; i++) {
            size_t k;
            for (k = 0; k < s_nwritten; k++)
                if (s_written[k] == s_check[i]) {
                    found++;
                    break;
                }
        }
        printf("%zu of %zu dumped textures found in the files\n", found, s_ncheck);
    }

    return 0;
}
