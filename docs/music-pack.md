# HQ music pack: notes

Work in progress. Goal: play the player's own lossless copies of the soundtrack in
place of the in-game ADX music (4-bit ADPCM), with game edits recreated from a
shipped edit list (timestamps and gains only, never audio). Off by default
(`music_pack` in jsrf.ini).

## Track table

Titles and artists come from the Garage jukebox tables in `default.xbe`
(titles at VA 0x215D50, artists at 0x215DC8, 30 entries, parallel). File names
are in `Media/Z_ADX/BGM`. All BGM files are ADX v3, stereo, 44.1 kHz.

| ADX file | Title | Artist | 2002 OST track |
|---|---|---|---|
| buttrfly | Fly Like a Butterfly | Hideki Naganuma | 02 |
| concept | The Concept of Love | Hideki Naganuma | 01 |
| dealer | Funky Dealer | Hideki Naganuma | 03 |
| future | Shape Da Future | Hideki Naganuma | 04 |
| pathetic | Teknopathetic | Hideki Naganuma | 05 |
| oldies | Oldies but Happies | Hideki Naganuma | 06 |
| likeit | Like It Like This Like That | Hideki Naganuma | 07 |
| lovelove | I Love Love You (Love Love Super Dimension Mix) | Guitar Vader, remixed by Hideki Naganuma | 08 |
| baby_t | Baby-T | Guitar Vader | 09 |
| ? (g_park?) | Humming the Bassline (D.S. Remix) | Hideki Naganuma, remixed by Deavid Soul | 10 |
| rockiton | Rock It On (D.S. Remix) | Hideki Naganuma, remixed by Deavid Soul | 11 |
| sneakman | Sneakman (Toronto Mix) | Hideki Naganuma, remixed by Toronto | 12 |
| whatbout | What About the Future | Richard Jacques | 13 |
| bokfresh | Bokfresh | Richard Jacques | 14 |
| letmom | Let Mom Sleep (No Sleep Remix) | Hideki Naganuma, remixed by Richard Jacques | 15 |
| thats | That's Enough (B.B. Rights Mix) | Hideki Naganuma, remixed by B.B. Rights | 16 |
| sweet | Sweet Soul Brother (B.B. Rights Mix) | Hideki Naganuma, remixed by B.B. Rights | 17 |
| grace | Grace & Glory (B.B. Rights Mix) | Hideki Naganuma, remixed by B.B. Rights | 18 |
| aisle10 | Aisle 10 (Hello Allison) | Scapegoat Wax | none |
| answer | The Answer (Latch Bros Remix) | Bran Van 3000, remixed by The Latch Brothers | none |
| birthday | Birthday Cake | Cibo Matto | none |
| bounce | Latch Brother Bounce | The Latch Brothers | none |
| intent | Statement of Intent | bis | none |
| koto | Koto Stomp | The Latch Brothers | none |
| latchula | Count Latchula | The Latch Brothers | none |
| mic | Rockin' the Mic (Latch Bros Remix) | The Prunes, remixed by The Latch Brothers | none |
| model | I'm Not a Model | Russell Simins | none |
| poompoom | Me Likey the Poom Poom | The Latch Brothers | none |
| scrappy | The Scrappy (Latch Bros Remix) | BS 2000, remixed by The Latch Brothers | none |
| victory | Ill Victory Beat | The Latch Brothers | none |

Not in the jukebox (game cues): title, g_park, ending, ending_l, ending_s, clear,
g_over, clr_dj1, dj_demo1. OST tracks 19 (Jet Set Medley Future) and 20-22
(jingles) may cover some; the aligner will tell. The level music is 16 pre-mixed
sets (s_set_01a..09b, set_04, set_06), 11-26 min each, built from the songs above.

Only the exact version used in the game will align. For the remixes, an original
album version of the same song will not match.

## How the game plays music (CRI ADX, reverse engineered)

| Address | Role |
|---|---|
| `sub_0013AEB0(adxt, path)` | ADXT_StartFname: stops the stream, opens `path` (ADXF handle at adxt+8). 7 call sites; BGM ones in sub_00116AB0, sub_00117060 index the path table at 0x1D3878 (8-byte entries: id, path). |
| 0x27C720 | ADXT object array (+0 used, +1 state, 2 = playing, +4 ADXB). Server loop sub_0013BDF0. |
| `sub_00142D10` / `sub_00142C70(adxb)` | ADXB exec / ExecOneAdx: get a write window in the output ring (callback +0x88), set up (sub_00142A40), decode (sub_00143A20), finish (sub_00142BA0), commit (callback +0x90). |
| ADXB fields | +8 decoder, +0x50 input (ADX frames), +0x54 input bytes, +0x58 channels, +0x5C bytes/frame (18), +0x60 samples/frame (32), +0x64 output ring base, +0x6C right-channel offset, +0x70/+0x74/+0x78 write window, +0xA0 samples out, +0xA4 bytes in. |
| `sub_00143A20(dec)` | Decode step. dec: +0x0C state (2 run, 3 done), +0x10 frames decoded, +0x14 channels, +0x18 src, +0x1C frame count, +0x20/+0x24 left/right output (planar int16), +0x28/+0x2C history, +0x30/+0x32 coef1/coef2. |
| `sub_00144E00` | Mono frame decoder `(src, nframes, dst, hist, coef1, coef2)`, returns frames decoded (stops at an end marker: scale top bit set). |
| `sub_00145540` | Stereo dispatch on [0x2615B0]: `sub_00144F60` or `sub_00145210`. |

Neither ADXB nor the decoder keeps an absolute song position: the ADXT layer loops
by re-reading the file from the loop start, and decoding just continues.

## Runtime (phase 6b, built: src/jsrf_music.c, hooks in src/jsrf_overrides.c)

Switch: `jsrf.ini [audio] music_pack = <folder>` (env `JSRF_MUSIC_PACK`; launcher: Audio tab).
Empty = off, the default. A relative folder is taken from the exe's.

1. `sub_0013AEB0` (ADXT_StartFname): the generated body, then
   `jsrf_music_start(adxt, path)`. If `<pack>\<name>.flac` exists, the host copy
   of the ADX (via the kernel's path translation) is memory-mapped and the FLAC
   opened (dr_flac, `src/third_party/dr_flac.h`, public domain / MIT-0, dr_libs
   09e1d68). A stream not in the pack logs `not in the pack` and plays as before.
2. `sub_00143A20` (decode step): the generated body, then, if it decoded
   (state 1/2 before), `jsrf_music_decoded(dec, src, blocks, L, R)`. `blocks`
   (dec +0x10) counts 18-byte blocks of all channels together (stereo: L and R
   blocks interleaved, so `blocks / 2 * 32` samples per channel).
3. **Binding by content.** `[[adxt+4]+8]` is NOT the decoder the step runs on
   (title: 0x277180 vs 0x269A40), so a started stream is bound to the first
   decoder whose decoded bytes equal the file's first frames.
4. Position: the decoded bytes are matched against the mapped ADX at the
   expected offset (where the last step ended), the loop start, the first frame,
   then a full search (logged as a jump). On a match the planar int16 L/R output
   is overwritten with the pack's samples (24-bit FLAC, rounded to 16-bit). The
   FLAC seeks only on a jump. No match: the game's own decode stays
   (`lost the stream position`; full searches then only every 64 steps).
5. Log: `[MUSIC] <name>: from the pack`, `at <t> s (loop)` on jumps, and a summary
   per stream when it is replaced (`N s from the pack, M s left to the game`).

**Tests (12-08):**
- Tone pack (`title.flac`: a sine whose pitch steps every 0.5 s of the ADX timeline),
  70-80 s boot with `RECOMP_AUDIO_WAV`: the title music in the recording is all
  tone from ADX 0 s on, recording time vs ADX time a straight line (slope 1.00000,
  147 points, residual <= the 0.5 s step). No jumps, no lost position.
- Real pack, `tools/scenario.py run load_99th`: `g_park` 58.6 s from the pack,
  0 s left to the game, 0 jumps; `s_set_02a` started from the pack; scenario PASS,
  no new hitches (60 fps median).
- Not yet seen: a loop jump in game (title has no loop; the singles loop only
  after minutes) and a listen by ear.

## Census (phase 2, tools/adx_census.py)

Decoded offline with `tools/adxdec.c` (build: `tools/build_adxdec.cmd`). Times in seconds. Loop end equals the
stream end in every file. Every file clips at full scale (peak 32768), RMS about -10 to -12 dBFS.
Decoder not yet checked against the game or the OST; phase 3 (aligner on sweet vs OST 17) will show it.

| file | length | samples | loop start (s) | loop end (s) | peak | rms dBFS |
|---|---|---|---|---|---|---|
| aisle10 | 3:10.96 | 8421525 | 19.19 | 190.96 | 32768 | -11.9 |
| answer | 4:03.67 | 10745652 | 12.40 | 243.67 | 32768 | -12.1 |
| baby_t | 1:29.60 | 3951214 | 13.31 | 89.60 | 32768 | -10.2 |
| birthday | 2:43.84 | 7225226 | 17.61 | 163.84 | 32768 | -11.1 |
| bokfresh | 3:16.50 | 8665440 | 57.74 | 196.50 | 32768 | -11.6 |
| bounce | 4:19.17 | 11429312 | 16.65 | 259.17 | 32768 | -12.4 |
| buttrfly | 3:20.40 | 8837838 | 31.55 | 200.40 | 32768 | -9.8 |
| clear | 0:08.41 | 370840 | none | none | 32768 | -12.1 |
| clr_dj1 | 1:42.47 | 4518759 | 21.83 | 102.47 | 32768 | -11.3 |
| concept | 3:30.01 | 9261654 | 60.51 | 210.01 | 32768 | -11.2 |
| dealer | 3:22.07 | 8911323 | 11.13 | 202.07 | 32768 | -11.1 |
| dj_demo1 | 1:35.97 | 4232456 | 15.34 | 95.97 | 32540 | -11.3 |
| ending | 3:18.19 | 8739997 | none | none | 32768 | -12.4 |
| ending_l | 4:06.33 | 10862999 | none | none | 32768 | -10.7 |
| ending_s | 3:50.59 | 10168966 | none | none | 32768 | -10.7 |
| future | 3:30.46 | 9281202 | 94.16 | 210.46 | 32768 | -10.7 |
| g_over | 0:23.88 | 1052957 | 12.85 | 23.88 | 32768 | -13.7 |
| g_park | 4:08.35 | 10952255 | 1.49 | 248.35 | 32768 | -13.9 |
| grace | 3:46.23 | 9976931 | 41.27 | 226.23 | 32768 | -12.3 |
| intent | 2:43.39 | 7205282 | 49.45 | 163.39 | 32768 | -11.2 |
| koto | 2:50.47 | 7517532 | 59.11 | 170.47 | 32768 | -11.2 |
| latchula | 3:57.93 | 10492724 | 29.94 | 237.93 | 32768 | -8.6 |
| letmom | 3:11.70 | 8453875 | 15.64 | 191.70 | 32768 | -12.4 |
| likeit | 2:43.95 | 7230378 | 43.95 | 163.95 | 32768 | -12.2 |
| lovelove | 4:33.16 | 12046378 | 23.23 | 273.16 | 32768 | -10.9 |
| mic | 3:05.52 | 8181333 | 1.49 | 185.52 | 32768 | -14.5 |
| model | 3:07.21 | 8255955 | 2.02 | 187.21 | 32768 | -11.1 |
| oldies | 3:03.93 | 8111286 | 28.44 | 183.93 | 32768 | -11.4 |
| pathetic | 3:43.68 | 9864497 | 1.68 | 223.68 | 32768 | -12.5 |
| poompoom | 3:13.49 | 8532731 | 1.49 | 193.49 | 32768 | -9.9 |
| rockiton | 6:32.67 | 17316655 | 19.95 | 392.67 | 32768 | -11.9 |
| s_set_01a | 24:30.00 | 64827019 | 7.41 | 1461.71 | 32768 | -11.0 |
| s_set_01b | 24:21.72 | 64461930 | 7.41 | 1461.72 | 32768 | -11.0 |
| s_set_02a | 24:33.75 | 64992463 | 7.40 | 1473.75 | 32768 | -11.6 |
| s_set_02b | 24:33.75 | 64992463 | 7.40 | 1473.75 | 32768 | -11.6 |
| s_set_03a | 18:47.43 | 49719653 | 7.40 | 1127.43 | 32768 | -11.3 |
| s_set_03b | 18:47.43 | 49719653 | 7.40 | 1127.43 | 32768 | -11.3 |
| s_set_05a | 22:46.50 | 60262568 | 7.40 | 1366.50 | 32768 | -11.3 |
| s_set_05b | 22:46.50 | 60262568 | 7.40 | 1366.50 | 32768 | -11.3 |
| s_set_06 | 11:03.10 | 29242508 | 14.77 | 663.10 | 32768 | -10.0 |
| s_set_07a | 24:40.18 | 65275914 | 7.40 | 1480.18 | 32768 | -11.0 |
| s_set_07b | 24:40.17 | 65275658 | 7.40 | 1480.17 | 32768 | -11.0 |
| s_set_08a | 23:26.69 | 62034843 | 7.40 | 1406.69 | 32768 | -10.5 |
| s_set_08b | 23:26.69 | 62034843 | 7.40 | 1406.69 | 32768 | -10.5 |
| s_set_09a | 25:54.67 | 68560883 | 7.40 | 1554.67 | 32768 | -10.5 |
| s_set_09b | 25:54.68 | 68561171 | 7.41 | 1554.68 | 32768 | -10.5 |
| scrappy | 2:32.75 | 6736183 | 27.84 | 152.75 | 32768 | -8.0 |
| set_04 | 19:48.08 | 52394529 | 14.92 | 1188.08 | 32768 | -11.3 |
| set_06 | 10:55.93 | 28926348 | 7.60 | 655.93 | 32768 | -10.0 |
| sneakman | 3:56.85 | 10445007 | 26.27 | 236.85 | 32768 | -10.6 |
| sweet | 3:20.35 | 8835614 | 22.06 | 200.35 | 32768 | -12.4 |
| thats | 3:32.32 | 9363226 | 13.77 | 212.32 | 32768 | -11.4 |
| title | 3:40.65 | 9730496 | none | none | 32768 | -11.3 |
| victory | 2:56.21 | 7770728 | 47.58 | 176.21 | 32768 | -11.8 |
| whatbout | 4:05.06 | 10806963 | 3.27 | 245.06 | 32768 | -11.0 |

## Alignment findings (phase 3, tools/music_align.py)

Game ADX against the 2002 OST FLACs (sweet/17, pathetic/05, grace/18, thats/16):

- Same music (log-spectrogram correlation 0.97-0.98), but not the same waveform:
  sample correlation is only 0.5-0.85 even in the best window, residual ~0.8. The game's
  masters are a separate encode, with a slow time drift against the OST (sweet: the
  offset moves +6 samples per 10 s, 13 ppm) and +3-4 dB more above 10 kHz (ADPCM noise).
- Constant offset of about -56 000 to -57 500 samples (1.27-1.30 s): the game files start
  that much earlier than the album track's start (so the pack track needs ~1.3 s of lead).
- Lengths are not equal after all (sweet game 200.35 s, album 200.19 s; pathetic 223.68/225.75;
  grace 226.23/228.95; thats 212.32/213.53).
- Consequence: the edit list needs a linear time warp (offset + ppm drift) per segment, and the
  aligner must use windowed cross-correlation, not a global offset. Replacement is by
  position, so sub-millisecond phase differences do not matter in the pack.

## Phase 4: per-track alignment map (tools/music_map.py -> docs/music_map.json)
`python tools/music_map.py <BGM dir> <OST dir> docs/music_map.json [names]` aligns the 17 singles
(8 s windows, coarse decimated search for the first, narrow +-0.5 s tracking after, then the longest
line is extended outward and clamped into the source). Only sample positions, ppm and gain ship.
- All 17 map as ONE linear segment each (offset + ppm drift); no mid-track edits found. Game audio
  that falls outside the album track (lead-in, tail) stays game-only.
- Typical offset: game = OST + ~1.3 s lead-in (src_start 0 at adx ~1.3 s). Drift: ~0 for most,
  +13..+15 ppm for sweet/thats/grace, +35 for baby_t. Exceptions: whatbout (first ~16 s do not
  match; the intro differs), letmom (+5.7 s), sneakman (+3.2 s, a near-identical waveform, resid 0.02).
- Gain src/adx is 0.5-0.97: the game masters are louder; the pack should normalise to the game level.
- Next: level sets (s_set_*, set_*) against the singles/album tracks, then the runtime hook (phase 5).

## Phase 5: level sets against the 2002 OST (tools/music_sets.py -> docs/music_sets.json)
`python tools/music_sets.py <BGM dir> <OST dir> docs/music_sets.json [set ...]` (~3 min per set).
Each 8 s window (4 s step) is matched against ALL 22 album tracks at once (decimated xcorr on the
concatenated tracks, refined at full rate); runs on one track + one offset line merge into segments.
Coverage of each set by album audio (the rest = DJ voice, licensed songs, crossfades: game-only):

| set | cov | album tracks used (OST #) |
|---|---|---|
| s_set_01a/b | 97/99% | 2,3,8,11,13,15,19 |
| s_set_03a/b | 99%+ | 4,5,7,9,12,15,19 |
| s_set_07a/b | 100%+ | 2,4,5,11,12,13,19 (+20 in b) |
| s_set_09a/b | 81-82% | 1,2,3,5,8,12,19 |
| s_set_08a/b | 63% | 1,4,14,16,19 |
| s_set_05a/b | 61% | 6,7,9,16,17 |
| s_set_02a/b | 36-38% | 6,7,17 |
| s_set_06 / set_06 | 31-32% | 14 |
| set_04 | 0% | none (all licensed/other?) |

- OST 19 (Jet Set Medley Future) is inside most sets; 20 (Station #2) appears in 07b. Humming the
  Bassline (10) was not found in any set.
- Unmatched stretches are expected to be the 12 licensed songs (intent, victory, model, poompoom,
  birthday, answer, bounce, latchula, aisle10, koto, mic, scrappy; list from the JetSetPedia page).
  Answer and Scrappy remixes were never released, so they can never be packed.
- Known wart: coverage can exceed 100% because neighbouring segments overlap at the 8 s window
  edges; the edit-list builder must trim overlaps.
- a/b pairs map to the same tracks; their difference (order / DJ lines) is not yet examined.
- Next: phase 6 runtime hook; first check the decoder against RECOMP_AUDIO_WAV.

## Sources for the 12 licensed songs (JetSetPedia, Sega Retro, VGMdb, Discogs; 12-08)
The one disc to find is the **Jet Set Radio Future Music Sampler** (US pre-order CD, Wave Master/Grand
Royal MK-52005, 2002-02-25, 42:13, Discogs release 132516). Its 11 tracks:
1 Concept of Love (3:42, = OST), 2 Ill Victory Beat, 3 I'm Not a Model (4:18, has the verse the game cuts),
4 Me Likey the Poom Poom, 5 Birthday Cake (3:18), 6 Latch Brother Bounce, 7 Count Latchula, 8 Aisle 10 (3:45),
9 Koto Stomp, 10 Rockin' the Mic (Latch Brothers Remix), 11 What About the Future (4:19, vs game 4:05).
So it covers 9 of the 12 licensed game files (victory, model, poompoom, birthday, bounce, latchula, aisle10,
koto, mic) plus the full whatbout. Not on it:
- intent: Bis "Statement of Intent", Grand Royal (P) 1998 (likely the Intendo compilation; remix credit Jason Famous unverified)
- answer, scrappy: Latch Brothers remixes, never released (Bran Van 3000 "The Answer" / BS 2000 "The Scrappy"
  originals exist but are different mixes) -> stay game-only.
The Latch Brothers' Discogs page lists no other release of these. 2012 "Sega Original Tracks" omits Richard Jacques' songs.

## Decoder check (12-08): tools/adxdec.exe vs the game's own output
Recorded 60 s of the boot/front end with `RECOMP_AUDIO_WAV` (48 kHz device rate) and aligned it against
decoded BGM files. The music playing was `bounce.adx` (rec 40 s = adx 4.6 s; found by a decimated search of all 55 files).
- 0.5 s windows match the offline decode with residual 0.06-0.23 (the rest = 44.1->48 kHz resampler and SFX);
  gain recording/decode a constant ~0.31 (the game's volume), so the decoder is sample-faithful.
- The shift drifts ~-1.7 samples/s (~-39 ppm) = host clock vs 44.1 kHz stream; irrelevant for a hook keyed on the stream's own sample position.
- 8 s windows score worse only because of that drift. Use windows <= 1 s when comparing recordings.

## Phase 5b/6a: lossless collection + pack builder (12-08)
Source: archive.org "Jet Set Radio and Jet Set Radio Future Lossless Album Collection (FLAC+LOG+CUE)".
- Radio Sets FLACs, The Answer/The Scrappy (Latch Bros) FLACs, 2012 JSR bonus-disc title/ending and the
  2013 disc's Jet Set Groove #4 (= g_over) are rips of the game's own audio (residual 0.003-0.07): no gain.
- Real masters: JSRF Music Sampler (model, poompoom, birthday, latchula, aisle10, koto, mic, victory, bounce,
  whatbout), Bis Intendo (intent), 2013 SEGA Original Tracks 08 (g_park = Humming the Bassline D.S. Remix).
  `tools/music_licensed.py` -> docs/music_licensed.json (one linear segment each, game lead-in 1.2-1.5 s).
- birthday is cut into 3 pieces in the game: `tools/music_edits.py` (piecewise map) -> docs/music_edits.json, 99%.
- Open: ending_l/ending_s (partial match to Fly Like a Butterfly), clear/clr_dj1 (weak: Jet Set Groove #3),
  dj_demo1 (none). Still no source: answer, scrappy, jingles, non-DJ gaps in the sets.

`tools/music_build.py --bgm <BGM> --root <collection>/"Jet Set Radio Future" --out <dir> [names]` renders one
24-bit 44.1 kHz FLAC per ADX, same sample count as the ADX. Per segment: source resampled along its line
(offset + ppm, cubic), levelled to the game by smoothed per-frame RMS ratio (matches within ~0.2 dB);
sets are gated per 4096-sample frame by residual (auto = segment p25 + 0.15), so DJ voice and crossfades
stay game audio (2048-sample gate fades); overlaps cut at the midpoint; look-ahead limiter at 0.98
(the game masters are hard-clipped, the album is more dynamic). answer/scrappy skipped.
Result 12-08: singles/licensed 98-100% replaced, sets 17-78%, set_04 0%; intent needs a 2.5x boost
(Intendo master is quiet) so the limiter works hard there. Not yet listened to.
