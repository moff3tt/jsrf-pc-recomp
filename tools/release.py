"""Build a player release zip: dist/JSRF-PC-<version>.zip.

    python tools/release.py 0.1.0              # build, test, stage, zip, changelog
    python tools/release.py 0.1.0 --skip-test  # without the load_99th scenario
    python tools/release.py 0.1.0 --allow-dirty

Steps: both repos clean -> Release build -> load_99th scenario pass ->
stage an allow-listed set of files into dist/JSRF-PC-<version>/ -> guard
scan -> zip -> changelog -> print the git tag commands (it never tags or
pushes by itself).

Only files named in STAGE below are copied, so game data, logs, texture
dumps, music packs, header artwork and play-test evidence cannot slip in.
No jsrf.ini is shipped: the launcher writes one on first PLAY, and every
setting it does not name keeps the game's vanilla default.

The symbols file (jsrf_recomp.pdb) is kept beside the zip, not inside it,
to read crash reports from players later.
"""
import argparse
import glob
import os
import re
import shutil
import subprocess
import sys
import zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TOOLKIT = os.path.join(os.path.dirname(ROOT), "xboxrecomp")
DIST = os.path.join(ROOT, "dist")

# (source, path in the release). Sources are relative to ROOT; "@toolkit/" = ../xboxrecomp.
STAGE = [
    ("build/Release/jsrf_recomp.exe", "jsrf_recomp.exe"),
    ("JSRF Launcher.exe", "JSRF Launcher.exe"),
    ("launcher.ps1", "launcher.ps1"),
    ("extract_iso.ps1", "extract_iso.ps1"),
    ("launcher_assets/Jet Set.ttf", "launcher_assets/Jet Set.ttf"),
    ("launcher_assets/Jet Set Italic.ttf", "launcher_assets/Jet Set Italic.ttf"),
    ("launcher_assets/CREDITS.txt", "launcher_assets/CREDITS.txt"),
    ("docs/player-readme.txt", "README.txt"),
    ("LICENSE", "LICENSES/jsrf-pc-recomp-LICENSE.txt"),
    ("@toolkit/LICENSE", "LICENSES/xboxrecomp-LICENSE.txt"),
    ("@toolkit/NOTICE", "LICENSES/xboxrecomp-NOTICE.txt"),
    ("@toolkit/LICENSES/LGPL-2.1.txt", "LICENSES/LGPL-2.1.txt"),
    ("@toolkit/src/video/smaa/LICENSE.txt", "LICENSES/SMAA-LICENSE.txt"),
]

GAME_HINT = """\
The easy way: open "JSRF Launcher.exe", go to the Setup tab and choose your
Jet Set Radio Future (USA, Xbox) disc image (.iso). The launcher puts the game
here for you.

By hand: copy the files from your disc here, so that default.xbe sits directly
in this folder (game\\default.xbe), next to the game's other files and folders.
"""

# Anything matching these in the staged tree stops the release.
FORBIDDEN = re.compile(
    r"\.(xbe|iso|xiso|log|flac|adx|afs|dds|png|jpe?g|bmp|pdb|ini|bak|dmp)$"
    r"|(^|/)(Media|texture_\w+|shader_cache|screenshots|UDATA|tests)(/|$)",
    re.IGNORECASE)


def run(cmd, cwd=ROOT, check=True):
    print("  $", " ".join(cmd))
    return subprocess.run(cmd, cwd=cwd, check=check)


def git(repo, *args):
    return subprocess.run(["git", *args], cwd=repo, check=True, capture_output=True,
                          text=True, encoding="utf-8").stdout.strip()


def die(msg):
    print("release: " + msg, file=sys.stderr)
    sys.exit(1)


def find_cmake():
    c = shutil.which("cmake")
    if c:
        return c
    for base in (r"C:\Program Files\Microsoft Visual Studio", r"C:\Program Files (x86)\Microsoft Visual Studio"):
        hits = glob.glob(os.path.join(base, "*", "*", "Common7", "IDE", "CommonExtensions",
                                      "Microsoft", "CMake", "CMake", "bin", "cmake.exe"))
        if hits:
            return sorted(hits)[-1]
    die("cmake not found: install Visual Studio's C++ tools")


def check_clean(allow_dirty):
    for name, repo in (("jsrf", ROOT), ("xboxrecomp", TOOLKIT)):
        dirty = [l for l in git(repo, "status", "--porcelain", "--untracked-files=no").splitlines() if l]
        if dirty:
            msg = f"{name} has uncommitted changes:\n  " + "\n  ".join(dirty)
            if not allow_dirty:
                die(msg + "\n(commit them, or pass --allow-dirty for a test build)")
            print("WARNING: " + msg)


def last_tag():
    tags = git(ROOT, "tag", "-l", "v*", "--sort=-v:refname").splitlines()
    return tags[0] if tags else None


def toolkit_base(tag):
    """The toolkit commit the previous release was built from, from its tag message."""
    if tag:
        m = re.search(r"xboxrecomp ([0-9a-f]{7,40})", git(ROOT, "tag", "-l", "--format=%(contents)", tag))
        if m:
            return m.group(1)
    return "origin/main"  # tag without a toolkit note: list the fork's own commits


def grouped_log(repo, rng):
    groups = {}
    for line in git(repo, "log", "--no-merges", "--format=%s", rng).splitlines():
        m = re.match(r"([\w./ -]+?):\s+(.*)", line)
        area, text = (m.group(1), m.group(2)) if m else ("other", line)
        groups.setdefault(area, []).append(text)
    return groups


def changelog(version, prev_tag, tk_base, tk_head):
    out = [f"## {version}", ""]
    if not prev_tag:  # the whole bring-up history is noise to players
        return "\n".join(out + ["First release.", ""])
    jsrf_rng = f"{prev_tag}..HEAD"
    for title, repo, rng in (("Game (jsrf-pc-recomp)", ROOT, jsrf_rng),
                             ("Runtime (xboxrecomp fork)", TOOLKIT, f"{tk_base}..{tk_head}")):
        groups = grouped_log(repo, rng)
        if not groups:
            continue
        out += [f"### {title}", ""]
        for area in sorted(groups):
            out.append(f"- **{area}**")
            out += [f"  - {t}" for t in reversed(groups[area])]
        out.append("")
    return "\n".join(out)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("version", help="e.g. 0.1.0")
    ap.add_argument("--skip-build", action="store_true")
    ap.add_argument("--skip-test", action="store_true")
    ap.add_argument("--allow-dirty", action="store_true")
    a = ap.parse_args()
    sys.stdout.reconfigure(line_buffering=True)
    if not re.fullmatch(r"\d+\.\d+\.\d+", a.version):
        die("version must look like 0.1.0")
    ver = a.version
    with open(os.path.join(ROOT, "VERSION")) as f:
        stamped = f.read().strip()
    if stamped != ver:
        die(f"VERSION says {stamped}: set it to {ver} and commit first (the exe, log and launcher show it)")

    print("1. repos")
    check_clean(a.allow_dirty)
    jsrf_head = git(ROOT, "rev-parse", "--short", "HEAD")
    tk_head = git(TOOLKIT, "rev-parse", "--short", "HEAD")
    tk_branch = git(TOOLKIT, "rev-parse", "--abbrev-ref", "HEAD")
    print(f"   jsrf {jsrf_head}, xboxrecomp {tk_head} ({tk_branch})")

    if not a.skip_build:
        print("2. Release build")
        run([find_cmake(), "--build", "build", "--config", "Release"])
    if not a.skip_test:
        print("3. load_99th scenario")
        if run([sys.executable, "tools/scenario.py", "run", "load_99th"], check=False).returncode:
            die("load_99th failed: no release")

    print("4. stage")
    name = f"JSRF-PC-{ver}"
    stage = os.path.join(DIST, name)
    if os.path.exists(stage):
        shutil.rmtree(stage)
    for src, dst in STAGE:
        path = os.path.join(TOOLKIT, src[len("@toolkit/"):]) if src.startswith("@toolkit/") else os.path.join(ROOT, src)
        if not os.path.isfile(path):
            die(f"missing {path}")
        out = os.path.join(stage, dst)
        os.makedirs(os.path.dirname(out), exist_ok=True)
        shutil.copy2(path, out)
    os.makedirs(os.path.join(stage, "game"))
    with open(os.path.join(stage, "game", "PUT GAME FILES HERE.txt"), "w", newline="\r\n") as f:
        f.write(GAME_HINT)
    with open(os.path.join(stage, "BUILD.txt"), "w", newline="\r\n") as f:
        f.write(f"JSRF PC {ver}\njsrf-pc-recomp {jsrf_head}\nxboxrecomp {tk_head} ({tk_branch})\n")

    bad = []
    for d, _, files in os.walk(stage):
        for fn in files:
            rel = os.path.relpath(os.path.join(d, fn), stage).replace("\\", "/")
            if FORBIDDEN.search(rel):
                bad.append(rel)
    if bad:
        die("forbidden files staged:\n  " + "\n  ".join(bad))

    print("5. changelog")
    prev = last_tag()
    tk_base = toolkit_base(prev)
    notes = changelog(ver, prev, tk_base, tk_head)
    with open(os.path.join(stage, "CHANGELOG.md"), "w", encoding="utf-8") as f:
        f.write(f"# Changelog\n\n{notes}\n")
    with open(os.path.join(DIST, f"CHANGELOG-{ver}.md"), "w", encoding="utf-8") as f:
        f.write(notes + "\n")

    print("6. zip")
    zpath = os.path.join(DIST, name + ".zip")
    with zipfile.ZipFile(zpath, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        for d, _, files in os.walk(stage):
            for fn in sorted(files):
                p = os.path.join(d, fn)
                z.write(p, os.path.join(name, os.path.relpath(p, stage)))
    pdb = os.path.join(ROOT, "build", "Release", "jsrf_recomp.pdb")
    if os.path.isfile(pdb):
        shutil.copy2(pdb, os.path.join(DIST, f"{name}-symbols.pdb"))

    size = os.path.getsize(zpath) / (1 << 20)
    print(f"\nDone: {zpath} ({size:.1f} MB)")
    print(f"Changelog: {os.path.join(DIST, f'CHANGELOG-{ver}.md')}")
    print(f"\nAfter the smoke test, tag (not run for you):\n"
          f"  git -C {ROOT} tag -a v{ver} {jsrf_head} -m \"JSRF PC {ver} (xboxrecomp {tk_head})\"\n"
          f"  git -C {ROOT} push origin v{ver}\n"
          f"  git -C {TOOLKIT} push fork {tk_head}:refs/heads/{tk_branch}   # if not pushed yet")


if __name__ == "__main__":
    main()
