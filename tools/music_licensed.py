"""Phase 5b of the music pack: map the licensed-song ADX files onto the lossless sources.

  python tools/music_licensed.py <bgm_dir> <collection_dir/Jet Set Radio Future> [out.json] [name ...]

Same aligner as music_map.py (windowed xcorr, one linear segment + ppm per match), with
explicit pairs: JSRF Music Sampler, Bis "Intendo" and the Latch Brothers Answer/Scrappy.
Only positions ship; nothing from the sources is copied.
"""
import sys, os, json, soundfile as sf
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from music_map import load_adx, align, segments, extend, WIN

S = "2002 - Jet Set Radio Future Music Sampler/"
PAIRS = {
    "model": S + "03 I'm Not a Model.flac", "poompoom": S + "04 Me Likey the Poom Poom.flac",
    "birthday": S + "05 Birthday Cake.flac", "latchula": S + "07 Count Latchula.flac",
    "aisle10": S + "08 Aisle 10.flac", "koto": S + "09 Koto Stomp.flac",
    "mic": S + "10 Rockin' the Mic (The Latch Brothers Remix).flac",
    "victory": S + "02 Ill Victory Beat.flac", "bounce": S + "06 Latch Brother Bounce.flac",
    "whatbout": S + "11 What About the Future.flac",
    "g_park": "2013 - Jet Set Radio Future SEGA Original Tracks/08 - Humming The Bassline (D.S.Remix).flac",
    "intent": "1998 - Intendo/02 Statement of Intent.flac",
    "answer": "The Answer (The Latch Brothers Remix).flac",
    "scrappy": "The Scrappy (The Latch Brothers Remix).flac",
}

def main():
    bgm, root = sys.argv[1], sys.argv[2]
    out = sys.argv[3] if len(sys.argv) > 3 else os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "docs", "music_licensed.json")
    only = sys.argv[4:]; res = json.load(open(out)) if only and os.path.exists(out) else {}
    for name, rel in PAIRS.items():
        if only and name not in only: continue
        adx, r = load_adx(os.path.join(bgm, name + ".adx"))
        src, rs = sf.read(os.path.join(root, rel), dtype="float32"); src = src.mean(1)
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
