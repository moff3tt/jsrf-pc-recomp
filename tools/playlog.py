#!/usr/bin/env python3
"""One-screen summary of a play session's jsrf.log.

    python tools/playlog.py [jsrf.log] [--fps-low 55] [--hitches 10]

Prints what matters after a play session and skips the noise
([KERNEL], [TEXUSE], [READ], ...):

  - session start, length and how it ended
  - fps: median, worst, and the stretches below --fps-low
  - each F12 mark with its time, screenshot, fps either side and the
    hitches near it
  - hitches: count, the longest few
  - [HANG] / [CRASH] lines (thread stacks shortened)
  - [APU] voice-list repairs and other APU warnings, grouped
  - peak heap use and any allocation failures

Fps comes from the [GPU] report printed about every 10 s, so "fps either
side of a mark" means the reports just before and just after it in the log.
"""
import argparse
import re
import statistics
import sys
from collections import Counter, OrderedDict
from pathlib import Path

RE_START = re.compile(r"^\[LOG\] jsrf\.log, started (.+)$")
RE_FPS = re.compile(r"^\[GPU\] ([\d.]+) fps \((\d+) flips\)")
RE_MARK = re.compile(r"^\[MARK\] (\d+) at (\d\d:\d\d:\d\d), ([\d.]+) s, frame (\d+)")
RE_SHOT = re.compile(r"^\[MARK\] screenshot (.+)$")
RE_HITCH = re.compile(r"^\[HITCH\] (\d+) ms at ([\d.]+) s, frame (\d+)")
RE_HANG = re.compile(r"^\[HANG\]")
RE_CRASH = re.compile(r"\[CRASH\]|unhandled exception|access violation", re.I)
RE_APU = re.compile(r"^\[APU\] (.*)$")
RE_HEAP = re.compile(r"\[HEAP\] .*\(used (\d+)/(\d+)\)")
RE_FAIL = re.compile(r"out of memory|alloc(ation)? fail|\bOOM\b|FAILED", re.I)
RE_FBWIN = re.compile(r"\[FBWIN\] (.*)$")
RE_HEX = re.compile(r"\b(?:0x)?[0-9A-Fa-f]{4,}\b|\(\d+\)|\b\d+\b")

# APU lines that are start-up chatter or normal operation, not warnings.
APU_QUIET = ("initialized", "Using ", "RAM pointer", "MMIO base", "VP:",
             "DSP doorbell", "interrupt delivered")


def fmt_secs(s):
    s = int(s)
    return f"{s // 3600}:{s // 60 % 60:02d}:{s % 60:02d}" if s >= 3600 else f"{s // 60}:{s % 60:02d}"


def parse(path):
    d = dict(start=None, fps=[], marks=[], hitches=[], hang=[], crash=[],
             apu=OrderedDict(), heap_peak=(0, 0), fails=[], fbwin=[], last_t=0.0,
             lines=0)
    with open(path, encoding="utf-8", errors="replace") as f:
        for n, raw in enumerate(f, 1):
            d["lines"] = n
            line = raw.strip()
            if not line or line.startswith(("[KERNEL]", "[TEXUSE]", "[READ]", "[BRIDGE]", "[PATH]")):
                continue
            if m := RE_FPS.match(line):
                d["fps"].append((n, float(m[1])))
            elif m := RE_HITCH.match(line):
                d["hitches"].append((n, int(m[1]), float(m[2]), int(m[3])))
                d["last_t"] = max(d["last_t"], float(m[2]))
            elif m := RE_MARK.match(line):
                d["marks"].append(dict(line=n, num=int(m[1]), clock=m[2], t=float(m[3]),
                                       frame=int(m[4]), shot=None))
                d["last_t"] = max(d["last_t"], float(m[3]))
            elif m := RE_SHOT.match(line):
                if d["marks"]:
                    d["marks"][-1]["shot"] = Path(m[1]).name
            elif RE_HANG.match(line):
                d["hang"].append((n, line))
            elif m := RE_APU.match(line):
                msg = m[1]
                if not any(q in msg for q in APU_QUIET):
                    key = RE_HEX.sub("#", msg)
                    e = d["apu"].setdefault(key, [0, n, n, msg])
                    e[0] += 1
                    e[2] = n
            elif m := RE_HEAP.search(line):
                used, total = int(m[1]), int(m[2])
                if used > d["heap_peak"][0]:
                    d["heap_peak"] = (used, total)
            elif m := RE_FBWIN.search(line):
                d["fbwin"].append(m[1])
            elif m := RE_START.match(line):
                d["start"] = m[1]
            if RE_CRASH.search(line):
                d["crash"].append((n, line))
            elif RE_FAIL.search(line) and not line.startswith(("[GPU]", "[FILE]", "Mirror ")):
                d["fails"].append((n, line))
    return d


def fps_near(fps, line):
    before = [v for n, v in fps if n < line]
    after = [v for n, v in fps if n > line]
    b = f"{before[-1]:.1f}" if before else "-"
    a = f"{after[0]:.1f}" if after else "-"
    return b, a


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("log", nargs="?", default="jsrf.log")
    ap.add_argument("--fps-low", type=float, default=55.0, help="fps below this counts as a dip (default 55)")
    ap.add_argument("--hitches", type=int, default=10, help="how many of the longest hitches to list")
    ap.add_argument("--stack", type=int, default=12, help="lines of [HANG] output to show")
    args = ap.parse_args()

    path = Path(args.log)
    if not path.is_file():
        sys.exit(f"no log at {path}")
    d = parse(path)
    fps = d["fps"]
    # Reports come about every 10 s; use that when the log has no later timestamp.
    length = max(d["last_t"], len(fps) * 10.0)

    print(f"== {path}  ({d['lines']} lines)")
    print(f"started {d['start'] or '?'}, about {fmt_secs(length)} long; "
          f"ended: {d['fbwin'][-1] if d['fbwin'] else 'no window-close line (crash, hang or kill?)'}")

    if fps:
        vals = [v for _, v in fps]
        low = [(i, n, v) for i, (n, v) in enumerate(fps) if v < args.fps_low]
        print(f"\nfps: median {statistics.median(vals):.1f}, worst {min(vals):.1f}, "
              f"{len(low)}/{len(vals)} reports below {args.fps_low:g}")
        # Group consecutive low reports into stretches.
        runs, cur = [], []
        for i, n, v in low:
            if cur and i != cur[-1][0] + 1:
                runs.append(cur)
                cur = []
            cur.append((i, n, v))
        if cur:
            runs.append(cur)
        for r in sorted(runs, key=lambda r: min(v for *_, v in r))[:8]:
            print(f"  ~{fmt_secs(r[0][0] * 10)}  {len(r) * 10:>4} s  min {min(v for *_, v in r):.1f}  (line {r[0][1]})")

    print(f"\nmarks: {len(d['marks'])}")
    for mk in d["marks"]:
        b, a = fps_near(fps, mk["line"])
        near = [h for h in d["hitches"] if abs(h[2] - mk["t"]) <= 10]
        hs = ", ".join(f"{h[1]} ms @{h[2] - mk['t']:+.0f}s" for h in near) or "none"
        print(f"  #{mk['num']} {mk['clock']} ({fmt_secs(mk['t'])}, frame {mk['frame']})  "
              f"fps {b} -> {a}  hitches ±10s: {hs}  shot: {mk['shot'] or '-'}")

    h = d["hitches"]
    if h:
        buckets = Counter("≥250" if ms >= 250 else "100-249" if ms >= 100 else "<100" for _, ms, _, _ in h)
        print(f"\nhitches: {len(h)}  ({', '.join(f'{k}: {buckets[k]}' for k in ('<100', '100-249', '≥250') if buckets[k])})")
        for n, ms, t, fr in sorted(h, key=lambda x: -x[1])[:args.hitches]:
            print(f"  {ms:>5} ms at {fmt_secs(t)} frame {fr} (line {n})")
    else:
        print("\nhitches: 0")

    if d["hang"]:
        print(f"\nHANG: {len(d['hang'])} lines, first at line {d['hang'][0][0]}")
        for _, line in d["hang"][:args.stack]:
            print("  " + line)
    if d["crash"]:
        print(f"\nCRASH: {len(d['crash'])} lines")
        for n, line in d["crash"][:5]:
            print(f"  {n}: {line[:160]}")

    if d["apu"]:
        print(f"\nAPU warnings ({sum(e[0] for e in d['apu'].values())}):")
        for key, (cnt, first, last, sample) in d["apu"].items():
            print(f"  x{cnt:<4} lines {first}-{last}: {sample[:110]}")

    used, total = d["heap_peak"]
    if total:
        print(f"\nheap peak in logged allocations (start-up only): {used / 2**20:.1f} / {total / 2**20:.1f} MB ({100 * used / total:.0f}%)")
    if d["fails"]:
        print(f"failures: {len(d['fails'])}")
        for n, line in d["fails"][:5]:
            print(f"  {n}: {line[:160]}")


if __name__ == "__main__":
    main()
