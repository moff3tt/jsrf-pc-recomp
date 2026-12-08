#!/usr/bin/env python3
"""Scenario history dashboard: tests/out/history.html from every results.json.

    python tools/history.py [--open]

One standalone page (no network, no libraries): a pass/fail grid (case x run,
newest on the right, hover for details), a per-case chart of the worst mark
score over time and of the minimum fps, and the commits and GPU each run used.
Old results.json files (a bare list, no system info) are read too.
"""
import glob
import html
import json
import os
import re
import subprocess
import sys
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "tests", "out")
REPOS = [("jsrf", ROOT), ("toolkit", os.path.join(os.path.dirname(ROOT), "xboxrecomp"))]
MAX_COMMITS = 400


def load_commits():
    """[(epoch, repo, hash, subject)] from git log of each repo, newest first."""
    out = []
    for label, path in REPOS:
        if not os.path.isdir(os.path.join(path, ".git")):
            continue
        try:
            txt = subprocess.run(
                ["git", "-C", path, "log", "-n", str(MAX_COMMITS),
                 "--format=%at%x09%h%x09%s"],
                capture_output=True, text=True, timeout=30).stdout
        except (OSError, subprocess.SubprocessError):
            continue
        for line in txt.splitlines():
            a = line.split("	", 2)
            if len(a) == 3 and a[0].isdigit():
                out.append((int(a[0]), label, a[1], a[2]))
    return out


def stamp_epoch(stamp):
    try:
        return time.mktime(time.strptime(stamp, "%Y%m%d-%H%M%S"))
    except ValueError:
        return 0


def timeline(runs, commits):
    ev = [(t, "c", (repo, h, subj)) for t, repo, h, subj in commits]
    for stamp, system, results in runs:
        rs = [r for r in results if r.get("mode") == "run"]
        if rs:
            ev.append((stamp_epoch(stamp), "r", (stamp, system, rs)))
    ev.sort(key=lambda e: -e[0])
    if not ev:
        return ""
    o = ['<h2>Timeline (git + scenario runs)</h2><div class="tl">']
    day = None
    for t, kind, d in ev:
        dd = time.strftime("%Y-%m-%d %a", time.localtime(t))
        if dd != day:
            day = dd
            o.append('<div class="day">%s</div>' % dd)
        hm = time.strftime("%H:%M", time.localtime(t))
        if kind == "c":
            repo, h, subj = d
            m = re.match(r"^([A-Za-z0-9_ /.-]{1,24}):\s*(.*)$", subj)
            area, rest = (m.group(1), m.group(2)) if m else ("", subj)
            o.append('<div class="ev"><span class="t">%s</span><span class="tag %s">%s</span>'
                     '<code>%s</code> %s%s</div>' % (
                         hm, repo, repo, h,
                         '<b>%s</b> ' % html.escape(area) if area else "",
                         html.escape(rest)))
        else:
            stamp, system, rs = d
            ok = sum(1 for r in rs if r.get("status") == "pass")
            bad = [r.get("name") for r in rs if r.get("status") == "fail"]
            cls = "fail" if bad else "pass"
            g = (system.get("jsrf") or {}).get("commit")
            o.append('<div class="ev run"><span class="t">%s</span><span class="tag %s">run</span>'
                     '<a href="%s/report.html">%d/%d passed</a>%s%s</div>' % (
                         hm, cls, html.escape(stamp), ok, len(rs),
                         " - failed: " + html.escape(", ".join(bad)) if bad else "",
                         " @ jsrf %s" % g if g else ""))
    o.append("</div>")
    return chr(10).join(o)


def load_runs():
    runs = []
    for f in sorted(glob.glob(os.path.join(OUT, "*", "results.json"))):
        stamp = os.path.basename(os.path.dirname(f))
        try:
            with open(f, encoding="utf-8") as fh:
                d = json.load(fh)
        except (OSError, ValueError):
            continue
        if isinstance(d, list):
            d = {"results": d, "system": {}}
        runs.append((stamp, d.get("system") or {}, d.get("results") or []))
    return runs


def worst_mark(r):
    """Largest mark score as a fraction of its threshold (>1 = fail)."""
    w = None
    for m in r.get("marks") or []:
        t = m.get("threshold") or 0.02
        s = m.get("score")
        if s is None:
            continue
        v = s / t
        w = v if w is None else max(w, v)
    return w


def min_fps(r):
    v = [p[1] for p in (r.get("fps") or []) if len(p) == 2 and p[0] > 15]
    return min(v) if v else None


def short(stamp):
    return "%s-%s-%s %s:%s" % (stamp[0:4], stamp[4:6], stamp[6:8],
                               stamp[9:11], stamp[11:13])


def spark(points, w=360, h=60, ymax=None, line="#9fdc3b", ref=None):
    """points: [(x_index, value|None)] over n runs; returns inline svg."""
    vals = [v for _, v in points if v is not None]
    if not vals:
        return '<span class="dim">no data</span>'
    top = ymax or max(vals + ([ref] if ref else [])) * 1.1 or 1
    n = max(len(points) - 1, 1)
    xy = [(4 + (w - 8) * i / n, h - 4 - (h - 8) * min(v, top) / top)
          for i, v in points if v is not None]
    s = ['<svg width="%d" height="%d" class="spark">' % (w, h)]
    if ref is not None:
        y = h - 4 - (h - 8) * min(ref, top) / top
        s.append('<line x1="0" x2="%d" y1="%.1f" y2="%.1f" stroke="#c0392b" '
                 'stroke-dasharray="3 3"/>' % (w, y, y))
    if len(xy) > 1:
        s.append('<polyline fill="none" stroke="%s" stroke-width="1.5" '
                 'points="%s"/>' % (line, " ".join("%.1f,%.1f" % p for p in xy)))
    for x, y in xy:
        s.append('<circle cx="%.1f" cy="%.1f" r="2.5" fill="%s"/>' % (x, y, line))
    s.append("</svg>")
    return "".join(s)


def build(runs):
    cases = {}
    for idx, (stamp, system, results) in enumerate(runs):
        for r in results:
            if r.get("mode") != "run":
                continue
            cases.setdefault(r.get("name", "?"), []).append((idx, stamp, system, r))
    cols = [stamp for stamp, _, _ in runs]
    css = """body{background:#16181c;color:#e6e6e6;font:14px Segoe UI,sans-serif;margin:24px}
h1{color:#9fdc3b;font-size:22px}h2{font-size:16px;margin:28px 0 8px;color:#9fdc3b}
table{border-collapse:collapse}td,th{padding:2px 4px;font-size:12px}
th.c{text-align:left;padding-right:14px}.dim{color:#888}
.cell{display:inline-block;width:14px;height:14px;margin:1px;border-radius:2px}
.pass{background:#3fa34d}.fail{background:#c0392b}.flaky{background:#d9a21b}.none{background:#2a2d33}
.spark{background:#1d2026;border-radius:4px;margin-right:12px;vertical-align:middle}
.card{background:#1d2026;border-radius:6px;padding:10px 14px;margin:10px 0}
a{color:#9fdc3b}
.tl{max-width:900px}.day{margin:14px 0 4px;color:#9fdc3b;font-weight:600;border-bottom:1px solid #2a2d33}
.ev{padding:2px 0;font-size:13px}.ev .t{color:#888;margin-right:8px;font-family:Consolas,monospace}
.tag{display:inline-block;min-width:46px;text-align:center;border-radius:3px;padding:0 5px;margin-right:8px;font-size:11px;color:#111}
.tag.jsrf{background:#9fdc3b}.tag.toolkit{background:#5dade2}.tag.pass{background:#3fa34d}.tag.fail{background:#c0392b;color:#fff}
.ev code{color:#888;margin-right:6px}.ev.run{background:#1d2026}"""
    o = ["<!doctype html><meta charset=utf-8><title>JSRF scenario history</title>"
         "<style>%s</style>" % css, "<h1>JSRF scenario history</h1>"]
    o.append('<p class="dim">%d runs, %d cases. Green pass, red fail, amber flaky. '
             'Hover a square for the run. Marks chart: worst mark score as a '
             'fraction of its threshold (dashed line = fail).</p>'
             % (len(runs), len(cases)))
    o.append(timeline(runs, load_commits()))
    o.append("<h2>Pass / fail by run</h2><table>")
    for name, rows in sorted(cases.items()):
        by = {i: (s, sy, r) for i, s, sy, r in rows}
        cells = []
        for i, stamp in enumerate(cols):
            if i not in by:
                continue  # only runs that included this case
            s, sy, r = by[i]
            st = r.get("status", "?")
            cls = st if st in ("pass", "fail", "flaky") else "none"
            tip = "%s %s" % (short(s), st)
            if r.get("reason"):
                tip += " - " + r["reason"]
            g = (sy.get("jsrf") or {}).get("commit")
            if g:
                tip += " | jsrf %s toolkit %s" % (
                    g, (sy.get("toolkit") or {}).get("commit", "?"))
            href = "%s/report.html" % s
            cells.append('<a href="%s" title="%s"><span class="cell %s"></span></a>'
                         % (html.escape(href), html.escape(tip, quote=True), cls))
        n_pass = sum(1 for _, _, _, r in rows if r.get("status") == "pass")
        o.append('<tr><th class="c">%s</th><td>%s</td><td class="dim">%d/%d pass</td></tr>'
                 % (html.escape(name), "".join(cells), n_pass, len(rows)))
    o.append("</table>")
    o.append("<h2>Trends per case</h2>")
    for name, rows in sorted(cases.items()):
        mk = [(k, worst_mark(r)) for k, (_, _, _, r) in enumerate(rows)]
        fp = [(k, min_fps(r)) for k, (_, _, _, r) in enumerate(rows)]
        sec = [(k, r.get("seconds")) for k, (_, _, _, r) in enumerate(rows)]
        o.append('<div class="card"><b>%s</b> <span class="dim">(%d runs, %s to %s)</span><br>'
                 % (html.escape(name), len(rows), short(rows[0][1]), short(rows[-1][1])))
        o.append('<span class="dim">marks</span> %s' % spark(mk, ymax=2.0, ref=1.0))
        o.append('<span class="dim">min fps</span> %s' % spark(fp, ymax=75, line="#5dade2"))
        o.append('<span class="dim">seconds</span> %s' % spark(sec, line="#d9a21b"))
        o.append("</div>")
    o.append("<h2>Latest run per case</h2><table>")
    o.append("<tr><th>case</th><th>status</th><th>when</th><th>jsrf</th>"
             "<th>toolkit</th><th>GPU</th><th>min fps</th><th>worst mark</th></tr>")
    for name, rows in sorted(cases.items()):
        _, s, sy, r = rows[-1]
        wm, mf = worst_mark(r), min_fps(r)
        o.append("<tr><td>%s</td><td>%s</td><td>%s</td><td>%s</td><td>%s</td>"
                 "<td>%s</td><td>%s</td><td>%s</td></tr>" % (
                     html.escape(name), r.get("status", "?"), short(s),
                     html.escape(str((sy.get("jsrf") or {}).get("commit", "-"))),
                     html.escape(str((sy.get("toolkit") or {}).get("commit", "-"))),
                     html.escape((r.get("adapter") or "-").split(" (")[0]),
                     "%.0f" % mf if mf else "-",
                     "%.2f" % wm if wm is not None else "-"))
    o.append("</table>")
    return "\n".join(o)


def main():
    runs = load_runs()
    if not runs:
        print("no results.json under", OUT)
        return 1
    path = os.path.join(OUT, "history.html")
    with open(path, "w", encoding="utf-8") as f:
        f.write(build(runs))
    print("wrote", path, "(%d runs)" % len(runs))
    if "--open" in sys.argv and hasattr(os, "startfile"):
        os.startfile(path)
    return 0


if __name__ == "__main__":
    sys.exit(main())
