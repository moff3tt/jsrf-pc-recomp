#!/usr/bin/env python3
"""Scenario tests: replay recorded pad input from a known save and check the
screen, the log and the frame rate.

    py -3 tools/scenario.py list [--json]
    py -3 tools/scenario.py new NAME --type bug|regression|area|system
                            (--save SAVE | --current) [--title ...]
    py -3 tools/scenario.py export NAME
    py -3 tools/scenario.py run [NAME ...] [--video] [--keep] [--env V=X]
    py -3 tools/scenario.py record NAME --save SAVE [--live FILE]
    py -3 tools/scenario.py calibrate NAME [--runs 3]
    py -3 tools/scenario.py bless NAME [--keep-waits]
    py -3 tools/scenario.py save-import NAME [DIR]

A scenario is a folder under tests/scenarios/<name>/:

    scenario.json   what to load and how strict to be (see below)
    movie.pad       the pad input (xboxrecomp pad movie, src/usb/pad_movie.h)
    ref/<n>.png     reference screens, one per wait and mark (gitignored:
                    game-derived; made by `bless` or `record`)

and saves live under tests/saves/<save>/ (gitignored), a copy of the
UDATA/TDATA tree a run starts from. The user's own saves are never touched:
each run gets a fresh copy through RECOMP_SAVE_DIR.

The game is not deterministic, so a movie is short segments joined by
checkpoints. At "N wait NAME" the toolkit holds the pad neutral and logs
it; this runner then screenshots until the screen matches ref/NAME.png and
creates sync/NAME, and the movie carries on from there. At "N mark NAME" the
toolkit takes a screenshot, which is compared with ref/NAME.png.

scenario.json:
    {
      "description": "...",
      "save": "ch2_garage",          # folder in tests/saves, or null: none
      "timeout": 240,                # whole run, seconds
      "after_end": 2,                # keep running after the movie ends
      "fps_min": 50,                 # lowest 10 s average allowed (optional)
      "env": {"RECOMP_X": "1"},      # extra switches for this scenario
      "waits": {"title": {"threshold": 0.05, "timeout": 90,
                           "min_secs": 0, "bless_after": 0}},
      "marks": {"garage": {"threshold": 0.06}}
    }
Defaults: wait threshold 0.05 and timeout 120 s; mark threshold 0.02 and
tile 0.12. "threshold" bounds the mean absolute difference of the two
screens at 160x120 (0..1), "tile" the same for the worst 10x10 tile of it,
which is what catches a small wrong area. `calibrate` sets both per mark
from the noise between a few good runs.

Output goes to tests/out/<time>/ with report.html (pass/fail, reference,
actual and difference images, fps, log problems and, with --video, a video
made from the run's screenshots).
"""
import argparse
import datetime
import html
import json
import os
import re
import shutil
import subprocess
import sys
import time

import numpy as np
from PIL import Image, ImageChops

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SCEN = os.path.join(ROOT, "tests", "scenarios")
SAVES = os.path.join(ROOT, "tests", "saves")
OUT = os.path.join(ROOT, "tests", "out")
EXE = os.path.join(ROOT, "build", "Release", "jsrf_recomp.exe")
CONFIG = os.path.join(SCEN, "scenario.ini")

CMP_SIZE = (160, 120)
REF_SIZE = (640, 480)

WAIT_DEFAULTS = {"threshold": 0.05, "timeout": 120, "min_secs": 0,
                 "bless_after": 0, "stable_secs": 2.0}
MARK_DEFAULTS = {"threshold": 0.02, "tile": 0.12}

RE_MOVIE = re.compile(r"PAD-MOVIE: (wait|mark|end) (\S*) ?frame (\d+)")
RE_SHOT = re.compile(r"\[GPU-D3D11\] screenshot (.+?) \(\d+x\d+\)")
RE_ADAPTER = re.compile(r"\[GPU-D3D11\] adapter: (.+)")
RE_FPS = re.compile(r"^\[GPU\] ([\d.]+) fps \((\d+) flips\)")
RE_PROBLEM = re.compile(r"FATAL|out of memory|stack overflow"
                        r"|unhandled exception|access violation"
                        r"|PAD-MOVIE: cannot|PAD-MOVIE: .*: line \d+",
                        re.I)


# ---- images -------------------------------------------------------------

def load_rgb(path):
    with Image.open(path) as im:
        return im.convert("RGB")


def scores(a, b):
    """(mean, tile): the mean absolute difference of two screens at
    160x120, 0 (same) .. 1, and the same for the worst of its 10x10-pixel
    tiles, which catches a wrong character or sign that the whole-screen
    mean averages away."""
    x = np.asarray(a.resize(CMP_SIZE, Image.BOX), dtype=np.float32)
    y = np.asarray(b.resize(CMP_SIZE, Image.BOX), dtype=np.float32)
    d = np.abs(x - y).mean(axis=2) / 255.0
    h, w = d.shape
    t = d[:h - h % 10, :w - w % 10].reshape(h // 10, 10, w // 10, 10)
    return float(d.mean()), float(t.mean(axis=(1, 3)).max())


def score(a, b):
    return scores(a, b)[0]


def diff_image(a, b, path):
    a = a.resize((320, 240), Image.BOX)
    b = b.resize((320, 240), Image.BOX)
    d = ImageChops.difference(a, b)
    d = Image.eval(d, lambda v: min(255, v * 4))
    d.save(path)


def save_small(im, path, size=REF_SIZE):
    im.resize(size, Image.BOX).save(path)


# ---- system capture -----------------------------------------------------

_system = None


def _git(path, *args):
    try:
        return subprocess.run(["git", "-C", path] + list(args),
                              capture_output=True, text=True,
                              timeout=20).stdout.strip()
    except (OSError, subprocess.SubprocessError):
        return ""


def _commit(path):
    if not path or not os.path.isdir(path):
        return None
    rev = _git(path, "rev-parse", "--short", "HEAD")
    if not rev:
        return None
    return {"commit": rev, "dirty": bool(_git(path, "status", "--porcelain",
                                               "--untracked-files=no"))}


def _toolkit_dir():
    try:
        with open(os.path.join(ROOT, "build", "CMakeCache.txt"),
                  encoding="utf-8", errors="replace") as f:
            for line in f:
                if line.startswith("XBOXRECOMP_DIR"):
                    return os.path.normpath(line.split("=", 1)[1].strip())
    except OSError:
        pass
    return None


def capture_system():
    """The machine and builds a run happened on (cached per process)."""
    global _system
    if _system is not None:
        return _system
    ps = ("$o=[ordered]@{};"
          "$os=Get-CimInstance Win32_OperatingSystem;"
          "$o.os=$os.Caption+' build '+$os.BuildNumber;"
          "$o.cpu=(Get-CimInstance Win32_Processor|select -First 1).Name.Trim();"
          "$o.ram_gb=[math]::Round($os.TotalVisibleMemorySize/1MB,1);"
          "$o.gpus=@(Get-CimInstance Win32_VideoController|%{[ordered]@{"
          "name=$_.Name;driver=$_.DriverVersion;"
          "vram_mb=[math]::Round($_.AdapterRAM/1MB)}});"
          "$o.display=(@(Get-CimInstance Win32_VideoController|"
          "?{$_.CurrentHorizontalResolution}|select -First 1|%{"
          "'{0}x{1} @ {2} Hz' -f $_.CurrentHorizontalResolution,"
          "$_.CurrentVerticalResolution,$_.CurrentRefreshRate}))[0];"
          "$o|ConvertTo-Json -Depth 4 -Compress")
    sysinfo = {}
    try:
        out = subprocess.run(["powershell", "-NoProfile", "-Command", ps],
                             capture_output=True, text=True,
                             timeout=60).stdout
        sysinfo = json.loads(out)
        if isinstance(sysinfo.get("gpus"), dict):
            sysinfo["gpus"] = [sysinfo["gpus"]]
    except (OSError, subprocess.SubprocessError, ValueError):
        sysinfo = {"error": "system query failed"}
    sysinfo["jsrf"] = _commit(ROOT)
    tk = _toolkit_dir()
    sysinfo["toolkit"] = _commit(tk)
    try:
        sysinfo["exe_built"] = datetime.datetime.fromtimestamp(
            os.path.getmtime(EXE)).strftime("%Y-%m-%d %H:%M")
    except OSError:
        sysinfo["exe_built"] = None
    _system = sysinfo
    return _system


def system_lines(sysinfo, adapter=None):
    """The system as short text lines (report box, bug report)."""
    def c(x):
        return "%s%s" % (x["commit"], "+dirty" if x["dirty"] else "") if x else "?"
    lines = ["OS: %s" % sysinfo.get("os", "?"),
             "CPU: %s, RAM %s GB" % (sysinfo.get("cpu", "?"),
                                     sysinfo.get("ram_gb", "?"))]
    for g in sysinfo.get("gpus") or []:
        if not g.get("vram_mb"):
            continue                    # virtual and USB display adapters
        lines.append("GPU: %s, driver %s, %s MB" % (g.get("name"),
                                                    g.get("driver"),
                                                    g.get("vram_mb")))
    if adapter:
        lines.append("Game used: %s" % adapter)
    lines.append("Display: %s" % sysinfo.get("display", "?"))
    lines.append("Build: jsrf %s, toolkit %s, exe built %s" % (
        c(sysinfo.get("jsrf")), c(sysinfo.get("toolkit")),
        sysinfo.get("exe_built")))
    return lines


# ---- scenarios ----------------------------------------------------------

def scenario_names():
    if not os.path.isdir(SCEN):
        return []
    return sorted(n for n in os.listdir(SCEN)
                  if os.path.isfile(os.path.join(SCEN, n, "scenario.json")))


def load_scenario(name):
    d = os.path.join(SCEN, name)
    with open(os.path.join(d, "scenario.json"), encoding="utf-8") as f:
        s = json.load(f)
    s["name"] = name
    s["dir"] = d
    s.setdefault("save", None)
    s.setdefault("timeout", 240)
    s.setdefault("after_end", 2)
    s.setdefault("env", {})
    s.setdefault("waits", {})
    s.setdefault("marks", {})
    s.setdefault("settings", "pinned")
    s.setdefault("case", {})
    return s


def settings_path(s):
    """The ini a scenario runs with: the pinned one, or the case's own copy
    of the player's jsrf.ini made at record time."""
    own = os.path.join(s["dir"], "settings.ini")
    if s.get("settings") == "own" and os.path.exists(own):
        return own
    return CONFIG


def wait_opts(s, name):
    o = dict(WAIT_DEFAULTS)
    o.update(s["waits"].get(name, {}))
    return o


def mark_opts(s, name):
    o = dict(MARK_DEFAULTS)
    o.update(s["marks"].get(name, {}))
    return o


def ref_path(s, name):
    return os.path.join(s["dir"], "ref", name + ".png")


# ---- one run of the game -------------------------------------------------

class Run:
    """The game, started from a scenario's save, and the log it writes."""

    def __init__(self, s, outdir, mode, video=False, live=None,
                 record_to=None, extra_env=None, play=False):
        self.s = s
        self.out = outdir
        self.mode = mode                  # run, bless or record
        self.video = video
        os.makedirs(outdir, exist_ok=True)
        self.shotdir = os.path.join(outdir, "shots")
        self.syncdir = os.path.join(outdir, "sync")
        self.savedir = os.path.join(outdir, "save")
        self.framedir = os.path.join(outdir, "frames")
        for d in (self.shotdir, self.syncdir, self.framedir):
            os.makedirs(d, exist_ok=True)
        if s.get("save"):
            src = os.path.join(SAVES, s["save"])
            if not os.path.isdir(src):
                raise SystemExit("no save %s (tests/saves/%s); see save-import"
                                 % (s["save"], s["save"]))
            shutil.copytree(src, self.savedir)
        else:
            os.makedirs(self.savedir, exist_ok=True)
        self.trigger = os.path.join(self.shotdir, "shot")
        self.log_path = os.path.join(outdir, "run.err")

        env = dict(os.environ)
        for k in [k for k in env if k.startswith("RECOMP_PAD_")]:
            del env[k]
        self.config = settings_path(s)
        env["RECOMP_CONFIG"] = self.config
        env["RECOMP_SAVE_DIR"] = self.savedir
        env["RECOMP_GPU_SHOT"] = self.trigger
        env["RECOMP_HANG_DUMP"] = "20"
        if record_to:
            env["RECOMP_PAD_RECORD"] = record_to
        else:
            env["RECOMP_PAD_MOVIE"] = os.path.join(s["dir"], "movie.pad")
            env["RECOMP_PAD_SYNC"] = self.syncdir
        if live:
            env["RECOMP_PAD_LIVE"] = live
        # "reads": the movie is played and recorded where the game reads the
        # pad (jsrf_overrides.c XInputGetState), read for read; a recording
        # replays to the frame. Older movies (load_99th) keep the flip clock.
        if record_to or s.get("clock"):
            env["RECOMP_PAD_CLOCK"] = "reads" if record_to else s["clock"]
        if self.config != CONFIG and not play:
            # The player's settings, minus whatever would disturb a replay.
            env["RECOMP_KEYBOARD"] = "0"
            env["RECOMP_MKB"] = "0"
            if not s["case"].get("keep_display"):
                env["RECOMP_DISPLAY_MODE"] = "windowed"
        env["RECOMP_SCREENSHOT_DIR"] = os.path.join(outdir, "f12")
        for k, v in s["env"].items():
            env[k] = str(v)
        for kv in extra_env or []:
            k, _, v = kv.partition("=")
            env[k] = v
        self.env_used = {k: v for k, v in env.items()
                         if k.startswith("RECOMP_")}
        try:
            shutil.copy(self.config, os.path.join(outdir, "settings.ini"))
        except OSError:
            pass
        with open(os.path.join(outdir, "env.json"), "w") as f:
            json.dump(self.env_used, f, indent=1)
        self.adapter = None
        self.log = open(self.log_path, "wb")
        self.t0 = time.time()
        self.proc = subprocess.Popen([EXE], cwd=ROOT, env=env,
                                     stdout=subprocess.DEVNULL,
                                     stderr=self.log)
        self.reader = open(self.log_path, "rb")
        self.partial = b""

        self.fps = []                 # (t, fps)
        self.problems = []
        self.shots = []               # (t, path)
        self.purposes = []            # what the next screenshot is for
        self.frame_n = 0
        self.asked_at = None          # oldest unanswered screenshot request
        self.last_frame_t = 0.0

    def elapsed(self):
        return time.time() - self.t0

    def lines(self):
        data = self.reader.read()
        if not data:
            return []
        data = self.partial + data
        parts = data.split(b"\n")
        self.partial = parts.pop()
        return [p.decode("utf-8", "replace").rstrip("\r") for p in parts]

    def request_shot(self, purpose=None):
        if not os.path.exists(self.trigger):
            if not self.purposes:
                self.asked_at = time.time()
            open(self.trigger, "ab").close()
        if purpose:
            self.purposes.append(purpose)

    def take_frame(self, path):
        """A video frame from a screenshot, then drop the big BMP unless a
        wait or mark needs it."""
        if not self.video:
            return
        try:
            im = load_rgb(path)
        except OSError:
            return
        fp = os.path.join(self.framedir, "f%05d.jpg" % self.frame_n)
        im.resize(REF_SIZE, Image.BOX).save(fp, quality=85)
        self.frame_n += 1

    def alive(self):
        return self.proc.poll() is None

    def stop(self):
        if self.alive():
            self.proc.kill()
            self.proc.wait()
        for line in self.lines():
            self.scan(line)
        self.log.close()
        self.reader.close()

    def scan(self, line):
        """Log checks common to every line."""
        m = RE_ADAPTER.search(line)
        if m and not self.adapter:
            self.adapter = m.group(1).strip()
        m = RE_FPS.search(line)
        if m:
            self.fps.append((round(self.elapsed(), 1), float(m.group(1))))
        if RE_PROBLEM.search(line) and len(self.problems) < 50:
            self.problems.append(line.strip())

    def make_video(self):
        if not self.video or self.frame_n < 2:
            return None
        try:
            import imageio_ffmpeg
            ff = imageio_ffmpeg.get_ffmpeg_exe()
        except Exception:
            ff = shutil.which("ffmpeg")
        if not ff:
            return None
        out = os.path.join(self.out, "run.mp4")
        fps = self.s.get("video_fps", 4)
        subprocess.run([ff, "-y", "-loglevel", "error", "-framerate", str(fps),
                        "-i", os.path.join(self.framedir, "f%05d.jpg"),
                        "-c:v", "libx264", "-pix_fmt", "yuv420p", out],
                       check=False)
        return out if os.path.exists(out) else None


def drive(run, s, mode):
    """Run the movie to its end, serving waits and collecting marks.
    Returns a result dict."""
    res = {"name": s["name"], "mode": mode, "waits": [], "marks": [],
           "status": "pass", "reason": ""}
    wait = None          # {"name", "since", "opts", "scores"}
    ended_at = None
    video_every = 1.0 / s.get("video_fps", 4) if run.video else None
    last_video = 0.0
    last_poll = 0.0
    last_shot_t = time.time()
    recent = []          # bless: (t, image) of the wait's recent shots

    def fail(reason):
        if res["status"] == "pass":
            res["status"] = "fail"
            res["reason"] = reason

    while True:
        now = time.time()
        for line in run.lines():
            run.scan(line)
            m = RE_MOVIE.search(line)
            if m:
                kind, name = m.group(1), m.group(2)
                if kind == "wait":
                    wait = {"name": name, "since": now,
                            "opts": wait_opts(s, name), "best": None}
                    recent = []
                    if wait["opts"].get("free"):
                        # No picture: release at once, so a checkpoint in
                        # live gameplay does not delay the input after it.
                        open(os.path.join(run.syncdir, name), "ab").close()
                        res["waits"].append({"name": name, "matched": True,
                                             "after": 0.0, "score": None,
                                             "free": True})
                        wait = None
                elif kind == "mark":
                    if not run.purposes:
                        run.asked_at = now
                    run.purposes.append(("mark", name))
                elif kind == "end":
                    ended_at = now
                continue
            m = RE_SHOT.search(line)
            if m:
                path = m.group(1)
                last_shot_t = now
                purposes, run.purposes = run.purposes, []
                for p in purposes:
                    if p[0] == "mark":
                        res["marks"].append(check_mark(run, s, mode, p[1],
                                                       path))
                    elif p[0] == "wait" and wait and p[1] == wait["name"]:
                        if serve_wait(run, s, mode, wait, path, recent, res):
                            wait = None
                run.take_frame(path)
                keep = {r.get("actual_bmp") for r in res["marks"]}
                if path not in keep and os.path.exists(path):
                    try:
                        os.remove(path)
                    except OSError:
                        pass
        if not run.alive():
            if ended_at is None:
                fail("the game exited (code %s) before the movie ended"
                     % run.proc.returncode)
            break
        if ended_at is not None and now - ended_at >= s["after_end"]:
            break
        if run.elapsed() > s["timeout"]:
            fail("timed out after %d s" % s["timeout"])
            break
        if wait:
            o = wait["opts"]
            if now - wait["since"] > o["timeout"]:
                fail("wait %s: no match in %d s (best score %s)"
                     % (wait["name"], o["timeout"],
                        "%.3f" % wait["best"] if wait["best"] is not None
                        else "none"))
                res["waits"].append({"name": wait["name"], "matched": False,
                                     "best": wait["best"]})
                if wait.get("best_im") is not None:
                    # Shown like a failed mark: the closest screen seen.
                    n = "wait-" + wait["name"]
                    ref = ref_path(s, wait["name"])
                    save_small(wait["best_im"], os.path.join(run.out,
                                                             n + ".png"))
                    shutil.copy(ref, os.path.join(run.out, "ref-" + n + ".png"))
                    diff_image(wait["best_im"], load_rgb(ref),
                               os.path.join(run.out, "diff-" + n + ".png"))
                    res["marks"].append({
                        "name": n, "threshold": wait["opts"]["threshold"],
                        "pass": False, "score": wait["best"],
                        "actual": n + ".png", "ref": "ref-" + n + ".png",
                        "diff": "diff-" + n + ".png"})
                break
            if now - last_poll >= 0.3 and not run.purposes:
                last_poll = now
                run.request_shot(("wait", wait["name"]))
        if video_every and now - last_video >= video_every:
            last_video = now
            run.request_shot()
        if (os.path.exists(run.trigger) and run.asked_at
                and now - max(run.asked_at, last_shot_t) > 30):
            fail("no frame presented for 30 s (hang?)")
            break
        time.sleep(0.05)

    run.stop()
    res["adapter"] = run.adapter
    res["seconds"] = round(run.elapsed(), 1)
    res["fps"] = run.fps
    res["problems"] = run.problems
    if run.problems:
        fail("log: " + run.problems[0])
    fmin = s.get("fps_min")
    steady = [f for t, f in run.fps[1:]]        # the first covers boot
    if fmin and steady and min(steady) < fmin:
        fail("fps %.1f below %s" % (min(steady), fmin))
    for mk in res["marks"]:
        if not mk["pass"]:
            fail("mark %s: score %.3f (max %.3f), worst tile %.3f (max %.3f)"
                 % (mk["name"], mk["score"], mk["threshold"],
                    mk.get("tile") or 0, mk.get("tile_threshold") or 0))
    return res


def serve_wait(run, s, mode, wait, path, recent, res):
    """One screenshot during a wait. True when the wait is met (sync made)."""
    name, o = wait["name"], wait["opts"]
    try:
        im = load_rgb(path)
    except OSError:
        return False
    waited = time.time() - wait["since"]
    met = False
    sc = None
    ref = ref_path(s, name)
    if mode == "run" or (mode == "bless" and os.path.exists(ref)
                         and run.keep_waits):
        if not os.path.exists(ref):
            res["reason"] = res["reason"] or "no reference for wait " + name
            return False
        sc = score(im, load_rgb(ref))
        if wait["best"] is None or sc < wait["best"]:
            wait["best"] = sc
            wait["best_im"] = im
        met = sc <= o["threshold"] and waited >= o["min_secs"]
    else:
        # Bless: met once the screen holds still for stable_secs (or after
        # bless_after seconds, for a screen that never holds still).
        now = time.time()
        recent.append((now, im))
        while recent and now - recent[0][0] > o["stable_secs"] + 0.5:
            recent.pop(0)
        if o["bless_after"]:
            met = waited >= o["bless_after"]
        elif waited >= max(o["min_secs"], o["stable_secs"]):
            span = now - recent[0][0]
            met = span >= o["stable_secs"] and all(
                score(r[1], im) <= 0.01 for r in recent)
        if met:
            os.makedirs(os.path.dirname(ref), exist_ok=True)
            save_small(im, ref)
    if met:
        open(os.path.join(run.syncdir, name), "ab").close()
        res["waits"].append({"name": name, "matched": True,
                             "after": round(waited, 1), "score": sc})
    return met


def check_mark(run, s, mode, name, path):
    o = mark_opts(s, name)
    r = {"name": name, "threshold": o["threshold"], "pass": True,
         "score": None, "tile": None, "tile_threshold": o["tile"],
         "actual_bmp": path}
    try:
        im = load_rgb(path)
    except OSError:
        r["pass"] = False
        r["score"] = 1.0
        return r
    act = os.path.join(run.out, "mark-%s.png" % name)
    save_small(im, act)
    r["actual"] = os.path.basename(act)
    ref = ref_path(s, name)
    if mode in ("bless", "record"):
        os.makedirs(os.path.dirname(ref), exist_ok=True)
        save_small(im, ref)
        r["score"] = 0.0
        return r
    if not os.path.exists(ref):
        r["pass"] = False
        r["score"] = 1.0
        r["missing_ref"] = True
        return r
    refim = load_rgb(ref)
    r["score"], r["tile"] = scores(im, refim)
    r["pass"] = r["score"] <= o["threshold"] and r["tile"] <= o["tile"]
    shutil.copy(ref, os.path.join(run.out, "ref-%s.png" % name))
    r["ref"] = "ref-%s.png" % name
    diff_image(im, refim, os.path.join(run.out, "diff-%s.png" % name))
    r["diff"] = "diff-%s.png" % name
    return r


# ---- report ---------------------------------------------------------------

def write_report(outdir, results):
    def esc(x):
        return html.escape(str(x))
    rows = []
    for r in results:
        sub = r.get("dir", r["name"]) + "/"
        st = r["status"]
        is_open = r.get("case", {}).get("status") == "open"
        ok = st in ("pass", "flaky")
        cls = "ok" if st == "pass" else "flaky" if st == "flaky" else "bad"
        fps = [f for t, f in r.get("fps", [])[1:]]
        fps_s = ("min %.1f / mean %.1f" % (min(fps), sum(fps) / len(fps))
                 if fps else "-")
        waits = "<br>".join(
            "%s: %s" % (esc(w["name"]),
                        ("matched after %ss (score %s)" % (
                            w["after"], "%.3f" % w["score"]
                            if w.get("score") is not None else "bless"))
                        if w["matched"] else "NO MATCH (best %s)" % (
                            "%.3f" % w["best"] if w.get("best") is not None
                            else "-"))
            for w in r["waits"]) or "-"
        marks = []
        for mk in r["marks"]:
            imgs = "".join(
                '<figure><img src="%s%s"><figcaption>%s</figcaption></figure>'
                % (esc(sub), esc(mk[k]), k) for k in ("ref", "actual", "diff")
                if mk.get(k))
            marks.append('<div class="mark %s"><b>%s</b> score %.3f '
                         '(max %.3f), worst tile %.3f (max %.3f)%s'
                         '<div class="imgs">%s</div></div>'
                         % ("ok" if mk["pass"] else "bad", esc(mk["name"]),
                            mk["score"] or 0, mk["threshold"],
                            mk.get("tile") or 0, mk.get("tile_threshold") or 0,
                            " - no reference" if mk.get("missing_ref") else "",
                            imgs))
        video = ('<a href="%srun.mp4">video</a>' % esc(sub)
                 if r.get("video") else "")
        probs = "<br>".join(esc(p) for p in r.get("problems", [])[:10])
        rows.append(
            '<section class="%s"><h2>%s %s%s</h2><p>%s</p>'
            '<table><tr><th>time</th><td>%s s</td></tr>'
            '<tr><th>fps (10 s windows)</th><td>%s</td></tr>'
            '<tr><th>waits</th><td>%s</td></tr>'
            '<tr><th>log</th><td><a href="%srun.err">run.err</a> %s<br>%s</td>'
            '</tr><tr><th>settings</th><td><a href="%ssettings.ini">'
            'settings.ini</a>, <a href="%senv.json">env.json</a>; game used '
            '%s</td></tr></table>%s</section>'
            % (cls, st.upper(), esc(r["name"]),
               " (open bug)" if is_open else "", esc(r["reason"]), r.get("seconds", "-"), fps_s,
               waits, esc(sub), video, probs, esc(sub), esc(sub),
               esc(r.get("adapter") or "?"), "".join(marks)))
    # Open bugs are listed apart and do not count in the total.
    counted = [r for r in results
               if r.get("case", {}).get("status") != "open"]
    n_ok = sum(r["status"] in ("pass", "flaky") for r in counted)
    n_flaky = sum(r["status"] == "flaky" for r in counted)
    syslines = "<br>".join(esc(x) for x in system_lines(
        capture_system(), next((r.get("adapter") for r in results
                                if r.get("adapter")), None)))
    rows_by_group = {}
    for r, row in zip(results, rows):
        g = ("Open bugs" if r.get("case", {}).get("status") == "open"
             else (r.get("case", {}).get("type") or "regression").title())
        rows_by_group.setdefault(g, []).append(row)
    body = "".join("<h3>%s</h3>%s" % (esc(g), "".join(v))
                   for g, v in sorted(rows_by_group.items(),
                                      key=lambda kv: kv[0] == "Open bugs"))
    page = """<!DOCTYPE html><html><head><meta charset="utf-8">
<title>JSRF scenarios %d/%d</title><style>
body{font:14px system-ui,sans-serif;margin:24px;background:#fafafa;color:#222}
section{background:#fff;border-left:6px solid #2a2;padding:8px 16px;
margin:12px 0}section.bad{border-color:#c22}section.flaky{border-color:#d9a400}
.sys{background:#fff;padding:8px 16px;margin:12px 0;font-size:13px;
color:#444;border:1px solid #ddd}
h2{margin:4px 0;font-size:17px}th{text-align:left;padding-right:12px;
vertical-align:top;font-weight:600}.mark{margin:8px 0}
.mark.bad b{color:#c22}.imgs{display:flex;gap:8px}
figure{margin:0}img{width:320px;image-rendering:auto;border:1px solid #ccc}
figcaption{font-size:12px;color:#666}</style></head><body>
<h1>JSRF scenarios: %d of %d passed%s</h1><p>%s</p>
<div class="sys"><b>System</b><br>%s</div>%s</body></html>
""" % (n_ok, len(counted), n_ok, len(counted),
       " (%d flaky)" % n_flaky if n_flaky else "",
       esc(datetime.datetime.now().strftime("%Y-%m-%d %H:%M")), syslines,
       body)
    path = os.path.join(outdir, "report.html")
    with open(path, "w", encoding="utf-8") as f:
        f.write(page)
    with open(os.path.join(outdir, "results.json"), "w") as f:
        json.dump({"system": capture_system(), "results": results}, f,
                  indent=1, default=str)
    try:  # keep the history dashboard current
        import history
        history.main()
    except Exception as e:
        print("history dashboard not updated: %s" % e)
    return path


# ---- commands ------------------------------------------------------------

def stamp_dir():
    d = os.path.join(OUT, datetime.datetime.now().strftime("%Y%m%d-%H%M%S"))
    os.makedirs(d, exist_ok=True)
    return d


def cleanup(run_dir):
    for sub in ("save", "frames", "shots", "sync"):
        shutil.rmtree(os.path.join(run_dir, sub), ignore_errors=True)


def cmd_run(a):
    names = a.names or scenario_names()
    if not names:
        raise SystemExit("no scenarios in tests/scenarios")
    out = stamp_dir()
    capture_system()
    results = []
    for n in names:
        s = load_scenario(n)
        print("== %s" % n, flush=True)
        r = None
        for attempt in range(a.retry + 1):
            sub = n if attempt == 0 else "%s-retry%d" % (n, attempt)
            run = Run(s, os.path.join(out, sub), "run", video=a.video,
                      extra_env=a.env)
            run.keep_waits = True
            first = r
            r = drive(run, s, "run")
            r["video"] = run.make_video()
            r["dir"] = sub
            if not a.keep:
                cleanup(run.out)
            if attempt:
                r["retried"] = True
                if r["status"] == "pass":
                    # Failed once, passed on the retry: unreliable.
                    r["status"] = "flaky"
                    r["reason"] = "failed first time: " + first["reason"]
                else:
                    r["reason"] = "failed again: " + r["reason"]
            print("   %s %s (%ss)" % (r["status"].upper(), r["reason"],
                                       r["seconds"]), flush=True)
            if r["status"] != "fail" or attempt == a.retry:
                break
        r["case"] = s["case"]
        results.append(r)
    rep = write_report(out, results)
    print("report: " + rep)
    return 1 if any(r["status"] == "fail" and r["case"].get("status") != "open"
                    for r in results) else 0


def cmd_bless(a):
    s = load_scenario(a.name)
    out = stamp_dir()
    run = Run(s, os.path.join(out, a.name), "bless", video=a.video)
    run.keep_waits = a.keep_waits
    r = drive(run, s, "bless")
    r["video"] = run.make_video()
    if not a.keep:
        cleanup(run.out)
    print("%s %s; references in %s" % (r["status"].upper(), r["reason"],
                                       os.path.join(s["dir"], "ref")))
    if r["status"] == "pass" and s["case"].get("status") == "open" \
            and not a.keep_open:
        cfg = read_case_json(s["dir"])
        cfg["case"]["status"] = "fixed"
        cfg["case"]["fixed"] = datetime.date.today().isoformat()
        write_case_json(s["dir"], cfg)
        print("case %s is now fixed (its references are the good picture)"
              % a.name)
    print("report: " + write_report(out, [r]))
    return 0 if r["status"] == "pass" else 1


def write_case_json(s_dir, cfg):
    with open(os.path.join(s_dir, "scenario.json"), "w", encoding="utf-8") as f:
        json.dump(cfg, f, indent=2)
        f.write("\n")


def read_case_json(s_dir):
    with open(os.path.join(s_dir, "scenario.json"), encoding="utf-8") as f:
        return json.load(f)


def cmd_record(a):
    d = os.path.join(SCEN, a.name)
    os.makedirs(d, exist_ok=True)
    sj = os.path.join(d, "scenario.json")
    if not os.path.exists(sj):
        write_case_json(d, {"description": "", "save": a.save, "timeout": 600,
                            "waits": {}, "marks": {}})
    s = load_scenario(a.name)
    if a.save:
        s["save"] = a.save
    cfg = read_case_json(d)
    if cfg.get("clock") != "reads":
        cfg["clock"] = "reads"          # see Run: env RECOMP_PAD_CLOCK
        write_case_json(d, cfg)
    if s["settings"] == "own":
        # The case replays with the player's settings as they are now.
        src = os.path.join(ROOT, "jsrf.ini")
        if os.path.exists(src):
            shutil.copy(src, os.path.join(d, "settings.ini"))
            print("settings: copied jsrf.ini to %s" % os.path.join(
                d, "settings.ini"), flush=True)
        else:
            print("settings: no jsrf.ini, using the pinned test settings",
                  flush=True)
    out = stamp_dir()
    movie = os.path.join(d, "movie.pad")
    live = os.path.abspath(a.live) if a.live else None
    # play=True: the keyboard stays on, you are playing the case.
    run = Run(s, os.path.join(out, a.name), "record", live=live,
              record_to=movie, play=True)
    print("recording to %s\nF8 = checkpoint, F7 = mark, F12 = bug moment "
          "(screenshot + log mark); close the game to finish.\nlog: %s"
          % (movie, run.log_path), flush=True)
    res = {"marks": []}
    seen_lines = 0                      # lines of the movie already reported
    while run.alive():
        for line in run.lines():
            run.scan(line)
            m = re.search(r"PAD-MOVIE: mark (\S+) frame", line)
            if m:
                run.purposes.append(("mark", m.group(1)))
            m = RE_SHOT.search(line)
            if m:
                purposes, run.purposes = run.purposes, []
                for p in purposes:
                    res["marks"].append(check_mark(run, s, "record", p[1],
                                                   m.group(1)))
        # One status line per checkpoint and mark, read from the movie file
        # the toolkit is writing.
        try:
            with open(movie, encoding="utf-8", errors="replace") as f:
                mv = f.read().splitlines()
        except OSError:
            mv = []
        for ln in mv[seen_lines:]:
            m = re.match(r"\s*(\d+)\s+(wait|mark)\s+(\S+)", ln)
            if m:
                print("%s %s (frame %s)" % (
                    "checkpoint" if m.group(2) == "wait" else "mark",
                    m.group(3), m.group(1)), flush=True)
        seen_lines = len(mv)
        time.sleep(0.2)
    run.stop()
    rec = os.path.join(d, "recorded")
    os.makedirs(rec, exist_ok=True)
    info = dict(capture_system())
    info["adapter"] = run.adapter
    info["recorded"] = datetime.datetime.now().strftime("%Y-%m-%d %H:%M")
    with open(os.path.join(rec, "system.json"), "w") as f:
        json.dump(info, f, indent=1)
    shutil.copy(run.log_path, os.path.join(rec, "record.log"))
    f12 = os.path.join(run.out, "f12")
    if os.path.isdir(f12):
        shutil.copytree(f12, os.path.join(rec, "f12"), dirs_exist_ok=True)
    print("recorded %s; references: %s" % (
        movie, ", ".join(mk["name"] for mk in res["marks"]) or "none"))
    print("next: run `bless %s` to make the waits' references" % a.name)
    return 0


def cmd_calibrate(a):
    """Run a scenario several times and set each mark's thresholds from the
    noise between good runs: worst seen x margin, plus a floor."""
    s = load_scenario(a.name)
    out = stamp_dir()
    seen = {}
    for i in range(a.runs):
        print("== %s, run %d of %d" % (a.name, i + 1, a.runs), flush=True)
        run = Run(s, os.path.join(out, "%s-%d" % (a.name, i)), "run",
                  extra_env=a.env)
        run.keep_waits = True
        r = drive(run, s, "run")
        cleanup(run.out)
        if any(not w["matched"] for w in r["waits"]) or r["reason"].startswith(
                ("the game", "timed", "no frame", "wait")):
            raise SystemExit("run %d did not complete: %s" % (i + 1,
                                                             r["reason"]))
        for mk in r["marks"]:
            if mk.get("missing_ref"):
                continue
            m, t = seen.get(mk["name"], (0.0, 0.0))
            seen[mk["name"]] = (max(m, mk["score"]), max(t, mk["tile"]))
    with open(os.path.join(s["dir"], "scenario.json"), encoding="utf-8") as f:
        cfg = json.load(f)
    marks = cfg.setdefault("marks", {})
    for name, (m, t) in sorted(seen.items()):
        o = marks.setdefault(name, {})
        o["threshold"] = round(m * a.margin + 0.005, 3)
        o["tile"] = round(t * a.margin + 0.02, 3)
        print("  %-14s mean %.4f -> %.3f   tile %.4f -> %.3f"
              % (name, m, o["threshold"], t, o["tile"]))
    with open(os.path.join(s["dir"], "scenario.json"), "w",
              encoding="utf-8") as f:
        json.dump(cfg, f, indent=2)
        f.write("\n")
    return 0


def cmd_save_import(a):
    src = a.dir or os.path.join(os.environ["LOCALAPPDATA"], "xboxrecomp")
    dst = os.path.join(SAVES, a.name)
    if os.path.exists(dst):
        raise SystemExit("%s exists" % dst)
    n = 0
    for sub in ("UDATA", "TDATA"):
        if os.path.isdir(os.path.join(src, sub)):
            shutil.copytree(os.path.join(src, sub), os.path.join(dst, sub))
            n += 1
    if not n:
        raise SystemExit("no UDATA or TDATA in " + src)
    print("saved %s -> %s" % (src, dst))
    return 0


def case_status(name):
    """The case's last replay from tests/out: 'pass', 'fail', 'flaky' or None."""
    if not os.path.isdir(OUT):
        return None
    for stamp in sorted(os.listdir(OUT), reverse=True):
        rj = os.path.join(OUT, stamp, "results.json")
        if not os.path.isfile(rj):
            continue
        try:
            with open(rj, encoding="utf-8") as f:
                data = json.load(f)
                for r in (data if isinstance(data, list)
                          else data.get("results", [])):
                    if r.get("name") == name and r.get("mode") == "run":
                        return {"result": r["status"], "when": stamp,
                                "reason": r.get("reason", ""),
                                "dir": os.path.join(OUT, stamp)}
        except (OSError, ValueError):
            continue
    return None


def cmd_new(a):
    d = os.path.join(SCEN, a.name)
    if os.path.exists(d):
        raise SystemExit("%s exists" % d)
    if not re.fullmatch(r"[A-Za-z0-9_-]+", a.name):
        raise SystemExit("name: letters, digits, _ and - only")
    save = a.save
    if a.current:
        save = a.name
        cmd_save_import(argparse.Namespace(name=a.name, dir=None))
    os.makedirs(d)
    settings = a.settings or ("own" if a.type == "bug" else "pinned")
    case = {"type": a.type, "title": a.title or a.name, "area": a.area or "",
            "chapter": a.chapter or "", "severity": a.severity or "",
            "expected": a.expected or "", "actual": a.actual or "",
            "status": "open" if a.type == "bug" else "fixed",
            "created": datetime.date.today().isoformat()}
    write_case_json(d, {"description": a.title or a.name, "save": save,
                        "timeout": 600, "settings": settings, "case": case,
                        "waits": {}, "marks": {}})
    with open(os.path.join(d, "notes.md"), "w", encoding="utf-8") as f:
        f.write(a.notes or "Steps:\n1. \n")
    print("case %s created in %s (settings: %s, save: %s)"
          % (a.name, d, settings, save))
    return 0


def cmd_export(a):
    s = load_scenario(a.name)
    c = s["case"]
    rec = os.path.join(s["dir"], "recorded")
    os.makedirs(rec, exist_ok=True)
    notes = ""
    try:
        with open(os.path.join(s["dir"], "notes.md"), encoding="utf-8") as f:
            notes = f.read().strip()
    except OSError:
        pass
    sysinfo = None
    sj = os.path.join(rec, "system.json")
    try:
        with open(sj, encoding="utf-8") as f:
            sysinfo = json.load(f)
    except (OSError, ValueError):
        sysinfo = capture_system()
    last = case_status(a.name)
    log = None
    if last:
        cand = os.path.join(last["dir"], a.name, "run.err")
        log = cand if os.path.exists(cand) else None
    log = log or os.path.join(rec, "record.log")
    summary = ""
    if os.path.exists(log):
        try:
            summary = subprocess.run(
                [sys.executable, os.path.join(ROOT, "tools", "playlog.py"),
                 log], capture_output=True, text=True, timeout=60
            ).stdout.strip()
        except (OSError, subprocess.SubprocessError):
            pass
    cfg_ini = os.path.join(s["dir"], "settings.ini")
    L = ["# %s" % (c.get("title") or a.name), "",
         "- Type: %s, status: %s" % (c.get("type", "?"), c.get("status", "?")),
         "- Area: %s, chapter: %s, severity: %s" % (
             c.get("area") or "-", c.get("chapter") or "-",
             c.get("severity") or "-"),
         "- Case: `tests/scenarios/%s` (replays with %s settings)"
         % (a.name, s["settings"]), "",
         "## Steps", "", notes or "(none written)", "",
         "## Expected", "", c.get("expected") or "-", "",
         "## Actual", "", c.get("actual") or "-", "",
         "## System", ""]
    L += ["- " + x for x in system_lines(sysinfo, sysinfo.get("adapter"))]
    L += ["", "## Settings", ""]
    if os.path.exists(cfg_ini):
        with open(cfg_ini, encoding="utf-8", errors="replace") as f:
            L += ["```ini", f.read().strip(), "```"]
    else:
        L.append("Pinned test settings (`tests/scenarios/scenario.ini`).")
    L += ["", "## Last replay", ""]
    if last:
        L.append("%s on %s%s" % (last["result"].upper(), last["when"],
                                 ": " + last["reason"] if last["reason"]
                                 else ""))
        L.append("Report: %s" % os.path.join(last["dir"], "report.html"))
    else:
        L.append("never replayed")
    marks = sorted(os.listdir(os.path.join(s["dir"], "ref"))) \
        if os.path.isdir(os.path.join(s["dir"], "ref")) else []
    L += ["", "Reference screens: %s" % (", ".join(marks) or "none"),
          "(drag them from `tests/scenarios/%s/ref` into the issue)" % a.name]
    if summary:
        L += ["", "## Log summary", "", "```", summary, "```"]
    path = os.path.join(rec, "report.md")
    with open(path, "w", encoding="utf-8") as f:
        f.write("\n".join(L) + "\n")
    print("report: " + path)
    return 0


def cmd_list(a):
    rows = []
    for n in scenario_names():
        s = load_scenario(n)
        refs = os.path.join(s["dir"], "ref")
        nref = len(os.listdir(refs)) if os.path.isdir(refs) else 0
        last = case_status(n)
        c = s["case"]
        rows.append({"name": n, "type": c.get("type", "regression"),
                     "status": c.get("status", "fixed"),
                     "title": c.get("title") or s.get("description", ""),
                     "area": c.get("area", ""), "settings": s["settings"],
                     "save": s["save"], "refs": nref,
                     "last_result": last["result"] if last else None,
                     "last_run": last["when"] if last else None,
                     "case": c})
    if a.json:
        print(json.dumps(rows, indent=1))
        return 0
    for r in rows:
        print("%-24s %-10s %-6s %-6s save=%-16s refs=%d  %s" % (
            r["name"], r["type"], r["status"], r["last_result"] or "-",
            r["save"], r["refs"], r["title"]))
    return 0


def main():
    p = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    sp = p.add_subparsers(dest="cmd", required=True)
    r = sp.add_parser("run")
    r.add_argument("names", nargs="*")
    r.add_argument("--video", action="store_true")
    r.add_argument("--retry", type=int, default=1,
                   help="rerun a failed case up to N times; a pass on the "
                        "retry is FLAKY (default 1)")
    r.add_argument("--keep", action="store_true",
                   help="keep the run's save copy and screenshots")
    r.add_argument("--env", action="append", metavar="VAR=VALUE",
                   help="an extra switch for every scenario (repeatable)")
    r.set_defaults(fn=cmd_run)
    b = sp.add_parser("bless")
    b.add_argument("name")
    b.add_argument("--keep-waits", action="store_true",
                   help="sync waits on their existing references")
    b.add_argument("--video", action="store_true")
    b.add_argument("--keep", action="store_true")
    b.add_argument("--keep-open", action="store_true",
                   help="do not flip an open bug case to fixed")
    b.set_defaults(fn=cmd_bless)
    c = sp.add_parser("record")
    c.add_argument("name")
    c.add_argument("--save")
    c.add_argument("--live", help="also read RECOMP_PAD_LIVE input from FILE")
    c.set_defaults(fn=cmd_record)
    k = sp.add_parser("calibrate")
    k.add_argument("name")
    k.add_argument("--runs", type=int, default=3)
    k.add_argument("--margin", type=float, default=1.5)
    k.add_argument("--env", action="append", metavar="VAR=VALUE")
    k.set_defaults(fn=cmd_calibrate)
    i = sp.add_parser("save-import")
    i.add_argument("name")
    i.add_argument("dir", nargs="?")
    i.set_defaults(fn=cmd_save_import)
    l = sp.add_parser("list")
    l.add_argument("--json", action="store_true")
    l.set_defaults(fn=cmd_list)
    n = sp.add_parser("new", help="create a case folder")
    n.add_argument("name")
    n.add_argument("--type", choices=("bug", "regression", "area", "system"),
                   default="bug")
    n.add_argument("--title")
    n.add_argument("--area")
    n.add_argument("--chapter")
    n.add_argument("--severity")
    n.add_argument("--expected")
    n.add_argument("--actual")
    n.add_argument("--notes")
    n.add_argument("--settings", choices=("own", "pinned"))
    g = n.add_mutually_exclusive_group(required=True)
    g.add_argument("--save", help="a folder in tests/saves")
    g.add_argument("--current", action="store_true",
                   help="import your current saves as tests/saves/<name>")
    n.set_defaults(fn=cmd_new)
    x = sp.add_parser("export", help="write recorded/report.md for NAME")
    x.add_argument("name")
    x.set_defaults(fn=cmd_export)
    a = p.parse_args()
    return a.fn(a)


if __name__ == "__main__":
    sys.exit(main())
