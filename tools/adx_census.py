"""Census of the game's BGM ADX files: runs tools/adxdec.exe on each and prints a
markdown table (length, loop, peak, rms). Usage: python tools/adx_census.py [dir]"""
import subprocess, sys, pathlib, re
from concurrent.futures import ThreadPoolExecutor
root = pathlib.Path(__file__).parent
d = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else root.parent / "game/Media/Z_ADX/BGM")
exe = root / "adxdec.exe"
def run(p):
    o = subprocess.run([str(exe), str(p)], capture_output=True, text=True).stdout
    return p.stem, dict(kv.split("=", 1) for kv in o.split()) if o else None
with ThreadPoolExecutor() as ex:
    rows = list(ex.map(run, sorted(d.glob("*.adx"))))
print("| file | length | samples | loop start (s) | loop end (s) | peak | rms dBFS |")
print("|---|---|---|---|---|---|---|")
import math
for n, r in rows:
    if not r: print(f"| {n} | FAILED |"); continue
    rate = int(r["rate"]); s = int(r["samples"]); t = s / rate
    lp = (f"{int(r['loop_start'])/rate:.2f} | {int(r['loop_end'])/rate:.2f}" if r["loop"] == "1" else "none | none")
    db = 20 * math.log10(max(float(r["rms"]), 1) / 32768)
    print(f"| {n} | {int(t//60)}:{t%60:05.2f} | {s} | {lp} | {r['peak']} | {db:.1f} |")
