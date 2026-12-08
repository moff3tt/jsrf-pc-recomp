"""Phase 4 of the music pack: map every game single onto its 2002-OST track.

  python tools/music_map.py <bgm_dir> <ost_dir> [out.json] [name ...]

For each game ADX that has an OST counterpart, decodes the ADX (adxdec.exe), then walks it in
windows. The first window of a segment is found by a global coarse search (decimated), the
following windows by a narrow full-rate search around the predicted position. Windows whose
offset sits on the running line (offset + ppm drift) extend the segment; a jump or a loss
of correlation starts a new one. Output: per track, a list of segments
  {adx_start, adx_end, src_start, src_end, ppm, gain, resid}   (all in samples at 44.1 kHz)
where src position = src_start + (adx - adx_start) * (1 + ppm*1e-6). Gaps are game-only
audio (the "adx" segments of the edit list). Nothing from the album is copied.
"""
import subprocess, sys, tempfile, os, json, numpy as np, soundfile as sf
from scipy.signal import fftconvolve, decimate

HERE = os.path.dirname(os.path.abspath(__file__))
PAIRS = {  # game name -> OST file prefix (track number)
    "concept": 1, "buttrfly": 2, "dealer": 3, "future": 4, "pathetic": 5, "oldies": 6,
    "likeit": 7, "lovelove": 8, "baby_t": 9, "rockiton": 11, "sneakman": 12, "whatbout": 13,
    "bokfresh": 14, "letmom": 15, "thats": 16, "sweet": 17, "grace": 18,
}
WIN, STEP, DEC = 8.0, 4.0, 8   # seconds, seconds, coarse decimation
GOOD = 0.93                      # resid above this = no match (waveforms differ: true matches sit ~0.5-0.9)


def load_adx(p):
    t = tempfile.mktemp(suffix=".wav")
    subprocess.run([os.path.join(HERE, "adxdec.exe"), p, t], check=True, capture_output=True)
    x, r = sf.read(t, dtype="float32"); os.remove(t); return x.mean(1), r


def ost_file(d, n):
    for f in sorted(os.listdir(d)):
        if f.startswith("%02d " % n) and f.endswith(".flac"): return os.path.join(d, f)
    raise FileNotFoundError(n)


def xcorr(src, w, lo, hi):
    """best src start in [lo,hi) for window w; returns (k, score, gain, resid)."""
    n = len(w); lo = max(lo, 0); hi = min(hi, len(src) - n)
    if hi <= lo: return None
    s = src[lo:hi + n]
    c = fftconvolve(s, w[::-1], mode="valid")
    e = np.sqrt(fftconvolve(s * s, np.ones(n, np.float32), mode="valid").clip(1e-9))
    sc = c / e; k = int(np.argmax(sc)); seg = s[k:k + n]
    g = float(seg @ w / (w @ w + 1e-12))
    res = float(np.sqrt(((seg - g * w) ** 2).mean() / ((seg ** 2).mean() + 1e-12)))
    return lo + k, float(sc[k]), g, res


def coarse(src_d, w, r):
    wd = decimate(w, DEC, zero_phase=True).astype(np.float32)
    k = xcorr(src_d, wd, 0, len(src_d))
    return None if k is None else k[0] * DEC


def align(adx, src, r):
    n = int(WIN * r); step = int(STEP * r)
    src_d = decimate(src, DEC, zero_phase=True).astype(np.float32)
    pts = []  # (adx_start, src_start, gain, resid)
    for st in range(0, len(adx) - n + 1, step):
        w = adx[st:st + n]
        if np.sqrt((w ** 2).mean()) < 1e-3: continue
        got = None
        if len(pts) and pts[-1][4] == "ok":
            pa, ps = pts[-1][0], pts[-1][1]
            pred = ps + (st - pa)
            got = xcorr(src, w, pred - r // 2, pred + r // 2)
        if got is None or got[3] > GOOD:
            c = coarse(src_d, w, r)
            if c is not None:
                got = xcorr(src, w, c - 2 * DEC * 4, c + 2 * DEC * 4)
        if got is None or got[3] > GOOD:
            pts.append((st, 0, 0, 1.0, "lost")); continue
        pts.append((st, got[0], got[2], got[3], "ok"))
    return pts


def segments(pts, n, r):
    """Group consecutive good windows whose offset stays within a few ms of a line."""
    segs, cur = [], []
    def flush():
        if len(cur) >= 2:
            a = np.array([p[0] for p in cur], float); o = np.array([p[1] - p[0] for p in cur], float)
            m, b = np.polyfit(a, o, 1)
            g = float(np.median([p[2] for p in cur])); rs = float(np.median([p[3] for p in cur]))
            a0, a1 = cur[0][0], cur[-1][0] + n
            segs.append({"adx_start": int(a0), "adx_end": int(a1),
                         "src_start": int(round(a0 + b + m * a0)), "src_end": int(round(a1 + b + m * a1)),
                         "ppm": round(m * 1e6, 2), "gain_src_per_adx": round(g, 4), "resid": round(rs, 3)})
    for p in pts:
        if p[4] != "ok": flush(); cur = []; continue
        if cur:
            a = np.array([q[0] for q in cur], float); o = np.array([q[1] - q[0] for q in cur], float)
            m = np.polyfit(a, o, 1)[0] if len(cur) > 1 else 0.0
            pred = o[-1] + m * (p[0] - a[-1])
            if abs((p[1] - p[0]) - pred) > r * 0.01:  # >10 ms off the line
                flush(); cur = []
        cur.append(p)
    flush()
    return segs


def extend(pts, segs, adx, src, r):
    """Grow the longest segment outward along its own line (fixes intros that locked on elsewhere)."""
    if not segs: return segs
    n = int(WIN * r); step = int(STEP * r)
    a = max(segs, key=lambda s: s["adx_end"] - s["adx_start"])
    m = a["ppm"] * 1e-6
    a0, s0 = a["adx_start"], a["src_start"]
    line = lambda x: s0 + (x - a0) * (1 + m)
    lo, hi = a["adx_start"], a["adx_end"]
    for direction in (-1, 1):
        x = lo - step if direction < 0 else hi - n + step
        while 0 <= x <= len(adx) - n:
            w = adx[x:x + n]
            if np.sqrt((w ** 2).mean()) < 1e-3: break
            g = xcorr(src, w, int(line(x)) - 441, int(line(x)) + 441)
            if g is None or g[3] > GOOD: break
            if direction < 0: lo = x
            else: hi = x + n
            x += direction * step
    if lo <= step: lo = 0                       # the last partial window is silence/fade: take the file edge
    if hi >= len(adx) - step: hi = len(adx)
    # clamp into the source: the game's lead-in (src < 0) and tail stay game-only audio
    if line(lo) < 0: lo = int(np.ceil(a0 + (0 - s0) / (1 + m)))
    if line(hi) > len(src): hi = int(np.floor(a0 + (len(src) - s0) / (1 + m)))
    a["adx_start"], a["adx_end"] = lo, hi
    a["src_start"], a["src_end"] = int(round(line(lo))), int(round(line(hi)))
    # drop segments swallowed by the anchor; trim overlaps
    keep = []
    for s in segs:
        if s is a: keep.append(s); continue
        if s["adx_end"] <= lo or s["adx_start"] >= hi: keep.append(s)
    return sorted(keep, key=lambda s: s["adx_start"])


def main():
    bgm, ost = sys.argv[1], sys.argv[2]
    out = sys.argv[3] if len(sys.argv) > 3 else os.path.join(HERE, "..", "music_map.json")
    only = sys.argv[4:]
    res = {}
    for name, num in PAIRS.items():
        if only and name not in only: continue
        adx, r = load_adx(os.path.join(bgm, name + ".adx"))
        src, rs = sf.read(ost_file(ost, num), dtype="float32"); src = src.mean(1)
        assert r == rs, (name, r, rs)
        pts = align(adx, src, r); segs = extend(pts, segments(pts, int(WIN * r), r), adx, src, r)
        cov = sum(s["adx_end"] - s["adx_start"] for s in segs) / len(adx)
        res[name] = {"rate": r, "adx_samples": len(adx), "src_samples": len(src), "coverage": round(cov, 3), "segments": segs}
        print(f"{name:9s} adx {len(adx)/r:7.1f}s src {len(src)/r:7.1f}s  coverage {cov*100:5.1f}%  segs {len(segs)}")
        for s in segs:
            print(f"    adx {s['adx_start']/r:7.1f}-{s['adx_end']/r:7.1f}s -> src {s['src_start']/r:7.1f}-{s['src_end']/r:7.1f}s  ppm {s['ppm']:+8.1f}  gain {s['gain_src_per_adx']:.3f} resid {s['resid']:.3f}")
        json.dump(res, open(out, "w"), indent=1)
    print("wrote", out)

if __name__ == "__main__": main()
