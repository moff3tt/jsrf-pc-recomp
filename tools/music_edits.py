"""Second pass for songs the game cut up (e.g. birthday): piecewise-linear map to the source.

  python tools/music_edits.py <adx> <source.flac> <name> [json]

1. the 8 s aligner gives the candidate offsets (src - adx) the song uses;
2. every 0.25 s step is classified by which candidate offset reproduces a 0.5 s window;
3. runs become segments; each offset is refined on the run's interior.
Joins land within one step (0.25 s); the builder crossfades over them.
"""
import sys, os, json, numpy as np, soundfile as sf
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from music_map import load_adx, align, xcorr

def main():
    adx_p, src_p, name = sys.argv[1:4]
    out = sys.argv[4] if len(sys.argv) > 4 else os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "docs", "music_edits.json")
    adx, r = load_adx(adx_p); src, _ = sf.read(src_p, dtype="float32"); src = src.mean(1)
    offs = []
    for p in align(adx, src, r):
        if p[4] == "ok" and p[3] < 0.3:
            o = p[1] - p[0]
            if not any(abs(o - q) < r // 4 for q in offs): offs.append(o)
    offs.sort(); print("candidate offsets (s):", [round(o / r, 2) for o in offs])
    W, S = r // 2, r // 4
    cls = []
    for st in range(0, len(adx) - W, S):
        w = adx[st:st + W]; best = None
        if np.sqrt((w ** 2).mean()) > 1e-3:
            for i, o in enumerate(offs):
                g = xcorr(src, w, st + o - 441, st + o + 441)
                if g and g[3] < 0.5 and (best is None or g[3] < best[1]): best = (i, g[3])
        cls.append((st, best[0] if best else -1))
    runs = []
    for st, c in cls:
        if runs and runs[-1][2] == c: runs[-1][1] = st + S
        else: runs.append([st, st + S, c])
    segs = []
    for a0, a1, c in runs:
        if c < 0 or a1 - a0 < r: print(f"  game-only {a0/r:7.2f}-{a1/r:7.2f}s"); continue
        a1 = min(a1 + S, len(adx))
        mid = (a0 + a1) // 2; w = adx[mid - r:mid + r]
        g = xcorr(src, w, mid - r + offs[c] - 441, mid - r + offs[c] + 441)
        o = g[0] - (mid - r); gain = g[2]; resid = g[3]
        lo = max(a0, -o); hi = min(a1, len(src) - o)
        segs.append({"adx_start": int(lo), "adx_end": int(hi), "src_start": int(lo + o), "src_end": int(hi + o),
                     "ppm": 0.0, "gain_src_per_adx": round(gain, 4), "resid": round(resid, 3)})
        print(f"  adx {lo/r:7.2f}-{hi/r:7.2f}s -> src {(lo+o)/r:7.2f}-{(hi+o)/r:7.2f}s gain {gain:.3f} resid {resid:.3f}")
    cov = sum(s["adx_end"] - s["adx_start"] for s in segs) / len(adx)
    print(f"coverage {cov*100:.1f}%")
    res = json.load(open(out)) if os.path.exists(out) else {}
    res[name] = {"rate": r, "adx_samples": len(adx), "src_samples": len(src), "coverage": round(cov, 3), "segments": segs}
    json.dump(res, open(out, "w"), indent=1)

if __name__ == "__main__": main()
