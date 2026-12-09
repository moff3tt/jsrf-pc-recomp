/* HQ music pack (jsrf_music.c): the decoded ADX music swapped for a
 * player-made pack, keyed by the stream's own sample position. */
#ifndef JSRF_MUSIC_H
#define JSRF_MUSIC_H

#include <stdint.h>

/* 1 when jsrf.ini [audio] music_pack names a folder that exists. */
int  jsrf_music_on(void);

/* ADXT_StartFname: the guest ADXT `adxt` now plays guest_path. Maps it to
 * <pack>\<name>.flac if the pack has one; the decoder that turns out to
 * read the file's first frames then plays from the pack. */
void jsrf_music_start(uint32_t adxt, const char *guest_path);

/* After a decode step of guest decoder `key`: `blocks` ADX blocks at src were decoded to
 * out_l / out_r (planar int16; out_r unused for mono). Overwrites them with
 * the pack's samples when the position is found. */
void jsrf_music_decoded(uint32_t key, const uint8_t *src, uint32_t blocks,
                        int16_t *out_l, int16_t *out_r);

#endif
