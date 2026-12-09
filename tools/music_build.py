"""Phase 6a of the music pack: render one lossless FLAC per game ADX, on the ADX's own timeline.

  python tools/music_build.py --bgm <Z_ADX/BGM> --root <collection>/"Jet Set Radio Future" --out <dir>
                              [--thresh auto|0.45] [--singles-gate] [name ...]

Inputs: docs/music_map.json (17 singles vs the 2002 OST), music_sets.json (level sets vs the OST),
music_licensed.json (Sampler/Intendo), music_edits.json (cut-up songs; beats the others).
All sources are the player's own files (BYO); only positions and gains live in the repo.

For every segment the aligned source is resampled along its line (offset + ppm) and levelled to the
game's master (local gain). A frame (4096 samples) is replaced only if the source still explains the
game audio there (residual < thresh): DJ voice, SFX-like content and crossfades fail the test and stay
the game's own audio. Gate edges crossfade over 2048 samples. Overlaps between segments are cut at
the midpoint. Output is 24-bit stereo 44.1 kHz FLAC, same sample count as the ADX.
"""
import sys, os, json, argparse, subprocess, tempfile, numpy as np, soundfile as sf
from scipy.ndimage import map_coordinates, median_filter, uniform_filter1d
HERE = os.path.dirname(os.path.abspath(__file__)); DOCS = os.path.join(HERE, "..", "docs")
sys.path.insert(0, HERE)
from music_map import PAIRS as SINGLES, ost_file
from music_licensed import PAIRS as LIC
FR, FADE = 4096, 2048


def decode_stereo(p):
    t = tempfile.mktemp(suffix=".wav")
    subprocess.run([os.path.join(HERE, "adxdec.exe"), p, t], check=True, capture_output=True)
    x, r = sf.read(t, dtype="float32", always_2d=True); os.remove(t); return x, r


def read_line(path, lo, hi, s0, ppm):
    """Source samples for adx index lo..hi along src = s0 + (x-lo)*(1+ppm*1e-6); zero outside the file."""
    n = hi - lo; k = 1 + ppm * 1e-6; info = sf.info(path)
    a = int(np.floor(s0)) - 8; b = int(np.ceil(s0 + n * k)) + 8
    a2, b2 = max(a, 0), min(b, info.frames)
    raw = sf.read(path, start=a2, frames=max(b2 - a2, 0), dtype="float32", always_2d=True)[0]
    if raw.shape[1] == 1: raw = np.repeat(raw, 2, 1)
    if abs(ppm * 1e-6 * n) < 0.5 and abs(s0 - round(s0)) < 1e-6:
        i0 = int(round(s0)) - a2; out = np.zeros((n, 2), np.float32)
        lo_c, hi_c = max(0, -i0), min(n, len(raw) - i0)
        if hi_c > lo_c: out[lo_c:hi_c] = raw[i0 + lo_c:i0 + hi_c]
        return out
    pos = (s0 + np.arange(n) * k) - a2
    return np.stack([map_coordinates(raw[:, c], [pos], order=3, mode="constant", cval=0.0) for c in range(2)], 1).astype(np.float32)


def gate(game, rep, thresh):
    """Per-frame level (src rms / game rms, smoothed) and residual gate -> (gain curve, mask, open fraction).
    thresh None = no gate (singles: the game masters differ from the album, residuals say nothing there);
    'auto' = segment baseline (25th percentile of frame residuals) + 0.15, for sets with DJ voice."""
    n = len(game); nf = n // FR + 1; pad = nf * FR - n
    gm = np.pad(game.mean(1), (0, pad)).reshape(nf, FR); sm = np.pad(rep.mean(1), (0, pad)).reshape(nf, FR)
    aa = (gm * gm).sum(1); ss = (sm * sm).sum(1); sa = (sm * gm).sum(1)
    live = (aa > 1e-7) & (ss > 1e-7)
    gc_f = np.sqrt(np.where(live, ss / np.maximum(aa, 1e-12), 1.0))
    gs = float(np.median(gc_f[live])) if live.any() else 1.0
    g = np.where(aa > 1e-9, sa / np.maximum(aa, 1e-9), 1.0)
    res = np.sqrt(np.maximum(ss - 2 * g * sa + g * g * aa, 0) / np.maximum(ss, 1e-12))
    if thresh is None: ok = live.copy()
    else:
        t = 0.15 + float(np.percentile(res[live], 25)) if (thresh == "auto" and live.any()) else float(thresh)
        ok = live & (res < t)
        ok = median_filter(ok.astype(np.uint8), size=3, mode="nearest").astype(bool)   # drop 1-frame blips
    gl = median_filter(np.where(live, gc_f, gs), size=9, mode="nearest")
    gl = np.clip(gl, 0.6 * gs, 1.7 * gs)
    m = uniform_filter1d(np.repeat(ok.astype(np.float32), FR)[:n], FADE, mode="nearest")
    gcs = uniform_filter1d(np.repeat(gl, FR)[:n].astype(np.float32), 4 * FR, mode="nearest")
    return gcs, m, float(ok.mean())


def limit(x, ceil=0.98, look=1024):
    """Look-ahead peak limiter, transparent below the ceiling."""
    from scipy.ndimage import minimum_filter1d
    env = np.abs(x).max(1)
    g = np.minimum(1.0, ceil / np.maximum(env, 1e-9)).astype(np.float32)
    g = minimum_filter1d(g, 2 * look + 1, mode="nearest")
    g = uniform_filter1d(g, look, mode="nearest")
    return x * np.minimum(g, 1.0)[:, None]


def tasks(only):
    T = {}; D = lambda f: json.load(open(os.path.join(DOCS, f)))
    for name, v in D("music_map.json").items(): T[name] = ("ost", v["segments"], SINGLES[name])
    sets = D("music_sets.json"); tracks = sets.pop("_tracks")
    for name, v in sets.items(): T[name] = ("set", v["segments"], tracks)
    for f in ("music_licensed.json", "music_edits.json"):
        for name, v in D(f).items(): T[name] = ("lic", v["segments"], LIC[name])
    T["birthday"] = ("lic", D("music_edits.json")["birthday"]["segments"], LIC["birthday"])
    for k in ("answer", "scrappy"): T.pop(k, None)   # the collection copies are game rips: nothing to upgrade
    return {k: v for k, v in T.items() if not only or k in only}


def trim(segs):
    segs = sorted(segs, key=lambda s: s["adx_start"]); out = []
    for s in segs:
        s = dict(s)
        if out and s["adx_start"] < out[-1]["adx_end"]:
            mid = (s["adx_start"] + out[-1]["adx_end"]) // 2
            for t, key in ((out[-1], "adx_end"), (s, "adx_start")):
                shift = mid - t[key]
                if key == "adx_start": t["src_start"] += int(round(shift * (1 + t["ppm"] * 1e-6)))
                else: t["src_end"] += int(round(shift * (1 + t["ppm"] * 1e-6)))
                t[key] = mid
        if s["adx_end"] > s["adx_start"]: out.append(s)
    return out


def main():
    ap = argparse.ArgumentParser(); ap.add_argument("names", nargs="*")
    ap.add_argument("--bgm", required=True); ap.add_argument("--root", required=True); ap.add_argument("--out", required=True)
    ap.add_argument("--thresh", default="auto", help="gate for level sets: number or auto"); ap.add_argument("--singles-gate", action="store_true", help="also gate singles with --thresh")
    a = ap.parse_args(); os.makedirs(a.out, exist_ok=True)
    ost = os.path.join(a.root, "2002 - Jet Set Radio Future Original Sound Tracks")
    manifest = {}
    for name, (kind, segs, ref) in tasks(a.names).items():
        game, r = decode_stereo(os.path.join(a.bgm, name + ".adx")); assert r == 44100
        n = len(game); done = 0; segs = trim(segs)
        for s in segs:
            if kind == "ost": path = ost_file(ost, ref)
            elif kind == "set": path = ost_file(ost, s["track"] + 1)   # track is the 0-based index into the sorted album
            else: path = os.path.join(a.root, ref)
            lo, hi = s["adx_start"], s["adx_end"]
            if hi - lo < FR: continue
            rep = read_line(path, lo, hi, s["src_start"], s["ppm"])
            g0 = game[lo:hi].copy()
            gc, m, frac = gate(g0, rep, (a.thresh if a.thresh == "auto" else float(a.thresh)) if (kind == "set" or a.singles_gate) else None)
            game[lo:hi] = g0 * (1 - m[:, None]) + (rep / gc[:, None]) * m[:, None]
            done += int(frac * (hi - lo))
        pk = float(np.abs(game).max())
        if pk > 0.98: game = limit(game)
        sf.write(os.path.join(a.out, name + ".flac"), game, 44100, subtype="PCM_24")
        manifest[name] = {"samples": n, "replaced": round(done / n, 3), "peak_before_limit": round(pk, 3)}
        print(f"{name:10s} replaced {100*done/n:5.1f}%  peak {pk:.3f}", flush=True)
        json.dump(manifest, open(os.path.join(a.out, "manifest.json"), "w"), indent=1)

if __name__ == "__main__": main()
