/*
 * HQ music pack: the game's music, decoded from a player-made pack instead
 * of the ADX files (jsrf.ini [audio] music_pack, off by default).
 *
 * A pack is a folder of FLACs, one per ADX file it replaces, named after it
 * (sweet.adx -> sweet.flac), on the ADX file's own timeline: sample n of the
 * FLAC is sample n of the ADX. tools/music_build.py makes one from the
 * player's own albums; docs/music-pack.md describes the whole design.
 *
 * The game keeps streaming and decoding its ADX as before, so loops, seeks,
 * fades, volume and pausing all stay the game's. After each decode step
 * (sub_00143A20, see jsrf_overrides.c) the decoded samples are overwritten
 * with the pack's samples at the same position. CRI's decoder keeps no song
 * position, so the position comes from the ADX bytes just decoded: they are
 * found in the host copy of the same ADX file, first where the last step
 * ended, then at the loop start, then anywhere. Where nothing matches (a
 * stream the pack does not know) the game's own decode is left alone.
 */
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define DR_FLAC_IMPLEMENTATION
#define DR_FLAC_NO_OGG
#include "third_party/dr_flac.h"

#include "jsrf_music.h"

BOOL xbox_translate_path(const char *xbox_path, WCHAR *host_path_buf, DWORD buf_size);

#define MUSIC_STREAMS       8
#define MUSIC_RESCAN_CALLS  64   /* decode steps between full searches once lost */

typedef struct {
    uint32_t adxt;              /* guest ADXT that started it; 0 = free slot */
    uint32_t key;               /* guest ADX decoder playing it; 0 = not seen yet */
    char     name[64];
    HANDLE   file, mapping;
    const uint8_t *adx;         /* the host ADX file, mapped */
    uint64_t adx_len;
    uint32_t data_off;          /* first frame */
    uint32_t block, ch;         /* bytes per block, channels */
    uint32_t frame_bytes;       /* block * ch: one 32-sample frame of all channels */
    uint64_t loop_off;          /* loop start frame, 0 = no loop */
    drflac  *flac;
    uint64_t flac_pos;          /* next frame flac would read */
    uint64_t next_off;          /* where the last step's bytes ended */
    int      started;           /* pack and ADX both open */
    int      lost;              /* last step matched nowhere */
    uint32_t since_scan;
    int32_t *buf;
    size_t   buf_frames;
    /* For the summary line. */
    uint64_t replaced, missed;
    uint32_t jumps, scans;
} music_stream;

static music_stream     s_streams[MUSIC_STREAMS];
static CRITICAL_SECTION s_cs;
static INIT_ONCE        s_once = INIT_ONCE_STATIC_INIT;
static WCHAR            s_pack[MAX_PATH];
static int              s_on;

static BOOL CALLBACK music_init(PINIT_ONCE o, PVOID p, PVOID *c)
{
    const char *v = getenv("JSRF_MUSIC_PACK");
    WCHAR dir[MAX_PATH];
    DWORD attr;
    (void)o; (void)p; (void)c;
    InitializeCriticalSection(&s_cs);
    if (!v || !*v)
        return TRUE;
    if (!MultiByteToWideChar(CP_ACP, 0, v, -1, dir, MAX_PATH))
        return TRUE;
    /* A relative folder is taken from the exe's, as the launcher writes it. */
    if (!(dir[0] && dir[1] == L':') && dir[0] != L'\\' && dir[0] != L'/') {
        WCHAR exe[MAX_PATH], *slash;
        GetModuleFileNameW(NULL, exe, MAX_PATH);
        slash = wcsrchr(exe, L'\\');
        if (slash) slash[1] = 0;
        _snwprintf_s(s_pack, MAX_PATH, _TRUNCATE, L"%ls%ls", exe, dir);
    } else {
        wcsncpy_s(s_pack, MAX_PATH, dir, _TRUNCATE);
    }
    attr = GetFileAttributesW(s_pack);
    if (attr == INVALID_FILE_ATTRIBUTES || !(attr & FILE_ATTRIBUTE_DIRECTORY)) {
        fprintf(stderr, "[MUSIC] pack folder %ls not found: music pack off\n", s_pack);
        return TRUE;
    }
    s_on = 1;
    fprintf(stderr, "[MUSIC] pack %ls\n", s_pack);
    return TRUE;
}

int jsrf_music_on(void)
{
    InitOnceExecuteOnce(&s_once, music_init, NULL, NULL);
    return s_on;
}

static uint32_t be16(const uint8_t *p) { return (uint32_t)p[0] << 8 | p[1]; }
static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }

static void stream_close(music_stream *s)
{
    if (!s->adxt)
        return;
    if (s->started)
        fprintf(stderr, "[MUSIC] %s: %.1f s from the pack, %.1f s left to the game, %u jump(s), %u search(es)\n",
                s->name, s->replaced / 44100.0, s->missed / 44100.0, s->jumps, s->scans);
    if (s->flac) drflac_close(s->flac);
    if (s->adx) UnmapViewOfFile(s->adx);
    if (s->mapping) CloseHandle(s->mapping);
    if (s->file && s->file != INVALID_HANDLE_VALUE) CloseHandle(s->file);
    free(s->buf);
    memset(s, 0, sizeof *s);
}

/* Map the host copy of the ADX and read the header fields the search needs. */
static int stream_map_adx(music_stream *s, const char *guest_path)
{
    WCHAR host[MAX_PATH];
    LARGE_INTEGER len;
    const uint8_t *h;
    if (!xbox_translate_path(guest_path, host, MAX_PATH))
        return 0;
    s->file = CreateFileW(host, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                          OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (s->file == INVALID_HANDLE_VALUE || !GetFileSizeEx(s->file, &len) || len.QuadPart < 0x40)
        return 0;
    s->mapping = CreateFileMappingW(s->file, NULL, PAGE_READONLY, 0, 0, NULL);
    if (!s->mapping)
        return 0;
    s->adx = MapViewOfFile(s->mapping, FILE_MAP_READ, 0, 0, 0);
    if (!s->adx)
        return 0;
    s->adx_len = (uint64_t)len.QuadPart;
    h = s->adx;
    if (h[0] != 0x80 || h[1] != 0)
        return 0;
    s->data_off = be16(h + 2) + 4;
    s->block = h[5];
    s->ch = h[7];
    if (h[4] != 3 || s->block != 18 || h[6] != 4 || s->ch < 1 || s->ch > 2 || s->data_off >= s->adx_len)
        return 0;
    s->frame_bytes = s->block * s->ch;
    /* v3 loop info: enabled at 0x18, loop start byte at 0x20. */
    if (h[18] == 3 && s->data_off >= 0x2C && be32(h + 0x18)) {
        uint64_t lb = be32(h + 0x20);
        if (lb > s->data_off && lb < s->adx_len && (lb - s->data_off) % s->frame_bytes == 0)
            s->loop_off = lb;
    }
    return 1;
}

void jsrf_music_start(uint32_t adxt, const char *guest_path)
{
    const char *base, *dot;
    WCHAR wpath[MAX_PATH];
    music_stream *s = NULL;
    size_t n;
    int i;

    if (!jsrf_music_on() || !adxt || !guest_path)
        return;
    EnterCriticalSection(&s_cs);
    for (i = 0; i < MUSIC_STREAMS; i++)
        if (s_streams[i].adxt == adxt)
            stream_close(&s_streams[i]);
    for (i = 0; i < MUSIC_STREAMS && !s; i++)
        if (!s_streams[i].adxt)
            s = &s_streams[i];
    if (!s)
        goto out;

    base = strrchr(guest_path, '\\');
    base = base ? base + 1 : guest_path;
    dot = strrchr(base, '.');
    n = dot ? (size_t)(dot - base) : strlen(base);
    if (n == 0 || n >= sizeof s->name)
        goto out;
    memcpy(s->name, base, n);
    s->name[n] = 0;
    _snwprintf_s(wpath, MAX_PATH, _TRUNCATE, L"%ls\\%.*hs.flac", s_pack, (int)n, base);
    if (GetFileAttributesW(wpath) == INVALID_FILE_ATTRIBUTES) {
        fprintf(stderr, "[MUSIC] %s: not in the pack; the game's audio\n", s->name);
        memset(s, 0, sizeof *s);
        goto out;   /* not in the pack: the game's own audio */
    }
    s->adxt = adxt;
    if (!stream_map_adx(s, guest_path)) {
        fprintf(stderr, "[MUSIC] %s: cannot read %s; using the game's audio\n", s->name, guest_path);
        stream_close(s);
        goto out;
    }
    s->flac = drflac_open_file_w(wpath, NULL);
    if (!s->flac || s->flac->sampleRate != 44100 || s->flac->channels != s->ch) {
        fprintf(stderr, "[MUSIC] %s: %ls is not %u-channel 44.1 kHz FLAC; using the game's audio\n",
                s->name, wpath, s->ch);
        stream_close(s);
        goto out;
    }
    s->next_off = s->data_off;
    s->started = 1;
    fprintf(stderr, "[MUSIC] %s: from the pack (%.1f s, ADX %.1f s%s)\n", s->name,
            s->flac->totalPCMFrameCount / 44100.0,
            (double)((s->adx_len - s->data_off) / s->frame_bytes) * 32 / 44100.0,
            s->loop_off ? ", loops" : "");
out:
    LeaveCriticalSection(&s_cs);
}

static int bytes_at(const music_stream *s, uint64_t off, const uint8_t *src, uint32_t nbytes)
{
    return off >= s->data_off && off + nbytes <= s->adx_len
        && (off - s->data_off) % s->frame_bytes == 0
        && memcmp(s->adx + off, src, nbytes) == 0;
}

/* Where in the file the decoded bytes came from, or UINT64_MAX. */
static uint64_t stream_find(music_stream *s, const uint8_t *src, uint32_t nbytes)
{
    uint64_t off, end;
    uint32_t head;
    if (bytes_at(s, s->next_off, src, nbytes))
        return s->next_off;
    if (s->loop_off && bytes_at(s, s->loop_off, src, nbytes))
        return s->loop_off;
    if (bytes_at(s, s->data_off, src, nbytes))
        return s->data_off;
    if (s->lost && ++s->since_scan < MUSIC_RESCAN_CALLS)
        return UINT64_MAX;
    s->since_scan = 0;
    s->scans++;
    memcpy(&head, src, 4);
    end = s->adx_len - nbytes;
    for (off = s->data_off; off <= end; off += s->frame_bytes)
        if (memcmp(s->adx + off, &head, 4) == 0 && memcmp(s->adx + off, src, nbytes) == 0)
            return off;
    return UINT64_MAX;
}

void jsrf_music_decoded(uint32_t key, const uint8_t *src, uint32_t blocks,
                        int16_t *out_l, int16_t *out_r)
{
    music_stream *s = NULL;
    uint32_t nbytes, frames;
    uint64_t off, pos, got, i;
    int k;

    if (!s_on || !key || !blocks)
        return;
    EnterCriticalSection(&s_cs);
    /* A started stream belongs to the first decoder whose bytes are its
     * first frames (the ADXT -> decoder links are not worth relying on). */
    for (k = 0; k < MUSIC_STREAMS && !s; k++) {
        music_stream *p = &s_streams[k];
        if (p->started && !p->key && blocks % p->ch == 0
                && bytes_at(p, p->data_off, src, blocks * p->block)) {
            int j;
            for (j = 0; j < MUSIC_STREAMS; j++)
                if (j != k && s_streams[j].key == key)
                    stream_close(&s_streams[j]);
            p->key = key;
            s = p;
        }
    }
    for (k = 0; k < MUSIC_STREAMS && !s; k++)
        if (s_streams[k].key == key)
            s = &s_streams[k];
    if (!s || blocks % s->ch)
        goto out;
    nbytes = blocks * s->block;
    frames = blocks / s->ch * 32;
    off = stream_find(s, src, nbytes);
    if (off == UINT64_MAX) {
        if (!s->lost)
            fprintf(stderr, "[MUSIC] %s: lost the stream position; the game's audio until it is found again\n", s->name);
        s->lost = 1;
        s->missed += frames;
        goto out;
    }
    if (s->lost || off != s->next_off) {
        fprintf(stderr, "[MUSIC] %s: at %.2f s%s\n", s->name,
                (double)((off - s->data_off) / s->frame_bytes) * 32 / 44100.0,
                off == s->loop_off ? " (loop)" : "");
        s->jumps++;
    }
    s->lost = 0;
    s->next_off = off + nbytes;
    pos = (off - s->data_off) / s->frame_bytes * 32;

    if (s->flac_pos != pos) {
        if (!drflac_seek_to_pcm_frame(s->flac, pos)) {
            s->flac_pos = UINT64_MAX;
            s->missed += frames;
            goto out;
        }
        s->flac_pos = pos;
    }
    if (s->buf_frames < frames) {
        int32_t *nb = realloc(s->buf, (size_t)frames * s->ch * sizeof *nb);
        if (!nb)
            goto out;
        s->buf = nb;
        s->buf_frames = frames;
    }
    got = drflac_read_pcm_frames_s32(s->flac, frames, s->buf);
    s->flac_pos += got;
    /* s32 full scale to s16, rounded (the pack is 24-bit). */
    for (i = 0; i < got; i++) {
        int64_t l = ((int64_t)s->buf[i * s->ch] + 0x8000) >> 16;
        out_l[i] = (int16_t)(l > 32767 ? 32767 : l < -32768 ? -32768 : l);
        if (s->ch == 2) {
            int64_t r = ((int64_t)s->buf[i * 2 + 1] + 0x8000) >> 16;
            out_r[i] = (int16_t)(r > 32767 ? 32767 : r < -32768 ? -32768 : r);
        }
    }
    s->replaced += got;
    s->missed += frames - got;
out:
    LeaveCriticalSection(&s_cs);
}
