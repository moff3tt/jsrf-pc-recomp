"""Align a game ADX against a source FLAC: python tools/music_align.py <adx> <flac>
Decodes the ADX with adxdec.exe, then for windows along the ADX finds the source offset by
FFT cross-correlation and the least-squares gain, and prints the segment map."""
import subprocess, sys, tempfile, os, numpy as np, soundfile as sf
from scipy.signal import fftconvolve
here = os.path.dirname(__file__)
def load_adx(p):
    t = tempfile.mktemp(suffix=".wav")
    subprocess.run([os.path.join(here, "adxdec.exe"), p, t], check=True, capture_output=True)
    x, r = sf.read(t, dtype="float32"); os.remove(t); return x, r
def main(adx, flac, win=10.0, step=10.0):
    a, ra = load_adx(adx); s, rs = sf.read(flac, dtype="float32")
    assert ra == rs, (ra, rs)
    am, sm = a.mean(1), s.mean(1); n = int(win * ra)
    print(f"adx {len(a)/ra:.2f}s  src {len(s)/ra:.2f}s")
    prev = None
    for st in range(0, len(am) - n, int(step * ra)):
        w = am[st:st + n]
        if np.sqrt((w**2).mean()) < 1e-3: print(f"{st/ra:7.1f}s silent"); continue
        c = fftconvolve(sm, w[::-1], mode="valid")
        e = np.sqrt(fftconvolve(sm**2, np.ones(n, np.float32), mode="valid").clip(1e-9))
        k = int(np.argmax(c / e)); seg = sm[k:k + n]
        g = float(seg @ w / (w @ w)); res = float(np.sqrt(((seg - g * w) ** 2).mean() / (seg**2).mean()))
        off = k - st
        tag = "" if prev == off else "  <- offset change"
        print(f"{st/ra:7.1f}s src {k/ra:8.2f}s off {off:+9d} gain {g:.3f}->src/adx resid {res:.4f}{tag}"); prev = off
if __name__ == "__main__": main(sys.argv[1], sys.argv[2])
