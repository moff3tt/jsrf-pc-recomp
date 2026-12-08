"""Phase 5 of the music pack: map the pre-mixed level sets onto the 2002-OST tracks.

  python tools/music_sets.py <bgm_dir> <ost_dir> [out.json] [set_name ...]

Every 8 s window of a set is searched against ALL album tracks at once (one decimated
cross-correlation against the concatenated tracks), the best hit is refined at full rate,
and consecutive windows on the same track and the same offset line are merged into segments
  {adx_start, adx_end, track, src_start, src_end, ppm, gain_src_per_adx, resid}
Samples at 44.1 kHz. Gaps = DJ voice, crossfades, licensed songs: game-only audio.
Only positions ship; nothing from the album is copied.
"""
import sys, os, json, numpy as np, soundfile as sf
from scipy.signal import fftconvolve, decimate
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from music_map import load_adx, xcorr, WIN, DEC

STEP = 4.0          # s between windows (half overlap: crossfades still hit clean halves)
GOOD = 0.93


def load_ost(d):
    names, tr = [], []
    for f in sorted(os.listdir(d)):
        if f.endswith(".flac"):
            x, r = sf.read(os.path.join(d, f), dtype="float32"); assert r == 44100
            names.append(f[:-5]); tr.append(x.mean(1))
    return names, tr


def build_index(tr):
    dec = [decimate(t, DEC, zero_phase=True).astype(np.float32) for t in tr]
    pad = 8                       # a gap between tracks so a hit cannot straddle two
    starts, pos, parts = [], 0, []
    for d in dec:
        starts.append(pos); parts.append(d); parts.append(np.zeros(pad * 2000, np.float32)); pos += len(d) + pad * 2000
    return np.concatenate(parts), np.array(starts)


def which(starts, k):
    i = int(np.searchsorted(starts, k, side="right") - 1); return i, k - starts[i]


def scan(adx, tr, big, starts, r):
    n = int(WIN * r); step = int(STEP * r); pts = []
    ones = np.ones(n // DEC, np.float32)
    e = np.sqrt(fftconvolve(big * big, ones, mode="valid").clip(1e-9))
    e = np.maximum(e, 0.3 * float(np.median(e)))   # zero gaps between tracks must not blow up the ratio
    for st in range(0, len(adx) - n + 1, step):
        w = adx[st:st + n]
        if np.sqrt((w ** 2).mean()) < 1e-3: continue
        wd = decimate(w, DEC, zero_phase=True).astype(np.float32)
        sc = fftconvolve(big, wd[::-1], mode="valid") / e
        k = int(np.argmax(sc)); i, ko = which(starts, k)
        c = int(ko) * DEC
        got = xcorr(tr[i], w, c - DEC * 4, c + DEC * 4)
        if got is None or got[3] > GOOD: continue
        pts.append((st, i, got[0], got[2], got[3]))
    return pts


def merge(pts, n, r):
    segs, cur = [], []
    def flush():
        if len(cur) >= 2:
            a = np.array([p[0] for p in cur], float); o = np.array([p[2] - p[0] for p in cur], float)
            m, b = np.polyfit(a, o, 1)
            a0, a1 = cur[0][0], cur[-1][0] + n
            segs.append({"adx_start": int(a0), "adx_end": int(a1), "track": cur[0][1],
                         "src_start": int(round(a0 + b + m * a0)), "src_end": int(round(a1 + b + m * a1)),
                         "ppm": round(m * 1e6, 2), "gain_src_per_adx": round(float(np.median([p[3] for p in cur])), 4),
                         "resid": round(float(np.median([p[4] for p in cur])), 3)})
    for p in pts:
        if cur:
            o = np.array([q[2] - q[0] for q in cur], float); a = np.array([q[0] for q in cur], float)
            m = np.polyfit(a, o, 1)[0] if len(cur) > 2 else 0.0
            pred = o[-1] + m * (p[0] - a[-1])
            if p[1] != cur[0][1] or p[0] - cur[-1][0] > 2 * int(STEP * r) or abs((p[2] - p[0]) - pred) > r * 0.01:
                flush(); cur[:] = []
        cur.append(p)
    flush()
    return segs


def main():
    bgm, ost = sys.argv[1], sys.argv[2]
    out = sys.argv[3] if len(sys.argv) > 3 else "docs/music_sets.json"
    only = sys.argv[4:]
    names, tr = load_ost(ost); big, starts = build_index(tr)
    res = json.load(open(out)) if os.path.exists(out) else {}
    res["_tracks"] = names
    for f in sorted(os.listdir(bgm)):
        nm = f[:-4]
        if not f.endswith(".adx") or "set" not in nm or (only and nm not in only): continue
        adx, r = load_adx(os.path.join(bgm, f)); n = int(WIN * r)
        segs = merge(scan(adx, tr, big, starts, r), n, r)
        cov = sum(s["adx_end"] - s["adx_start"] for s in segs) / len(adx)
        res[nm] = {"rate": r, "adx_samples": len(adx), "coverage": round(cov, 3), "segments": segs}
        print(f"{nm}: {len(adx)/r:7.1f}s coverage {cov*100:5.1f}% segs {len(segs)}")
        for s in segs:
            print(f"   {s['adx_start']/r:7.1f}-{s['adx_end']/r:7.1f}s -> [{s['track']+1:02d}] {s['src_start']/r:6.1f}-{s['src_end']/r:6.1f}s ppm {s['ppm']:+7.1f} g {s['gain_src_per_adx']:.2f} res {s['resid']:.2f}")
        json.dump(res, open(out, "w"), indent=1)

if __name__ == "__main__": main()
