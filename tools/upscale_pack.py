#!/usr/bin/env python3
"""Build a texture pack by AI-upscaling extracted or dumped textures.

    tools/.venv/Scripts/python tools/upscale_pack.py            # texture_extract -> texture_packs/hd
    ... upscale_pack.py --src texture_extract texture_dump       # plus textures dumped while playing
    ... upscale_pack.py --include "Title/*" --method lanczos --out x   # try a method on a few
    ... upscale_pack.py --compare "Title/Title/*" "Stage/Stg10_00/*"   # contact sheet of all methods

Sources are folders of PNGs named <w>x<h>_<key>.png, as written by
`jsrf_recomp.exe --extract-textures` and by [graphics] texture_dump. The output
keeps each file's relative path and name, so it is a texture pack as it stands:
point jsrf.ini at it ([graphics] texture_pack = texture_packs/hd).

Which upscaler a texture gets comes from tools/upscale_rules.txt: path
patterns, first match wins, each naming a method. A method is one or more
steps joined by "+", run in order:
    lanczos                   plain resize, x4
    esrgan:<model>            Real-ESRGAN's Vulkan build, tools/realesrgan
                              (realesrgan-x4plus-anime, realesrgan-x4plus,
                              realesr-animevideov3-x4)
    <name>                    tools/models/<name>.pth or .safetensors: any
                              model spandrel loads (OpenModelDB's ESRGAN,
                              Compact, SPAN, DAT...), run with PyTorch, so
                              this needs the tools venv (tools/setup_venv.txt)
e.g. "1x-DXTDecompressor-Source-V3 + 4xHDcube3_500k" cleans DXT blocks and
then upscales. The result is resized to --scale with Lanczos.

Hand-made art beats any model for text and logos. A PNG in texture_overrides
(any subfolder, any size) whose name ends _<key>.png is used as it is in place
of that texture's upscale.

What game textures need around the model:
  * Colour under transparent texels is undefined (often black in DXT data).
    It is filled from the nearest opaque texels first, or upscaled edges get
    dark fringes.
  * Many textures tile. Each is padded before upscaling and cropped after:
    with its own opposite edges where it tiles (so no seam), with its edges
    repeated where it does not (atlases, sprites), so nothing from the far
    side bleeds in. The renderer clamps sprites half an original texel
    inside their box, which keeps out what an upscale blends across a
    sprite's edge from its atlas neighbours.
  * Alpha is resized with Lanczos, not the model: fed a grey image a model
    invents detail and fills in fine cut-outs (fences, grates). Cut-out alpha
    (only fully transparent or fully opaque texels: DXT1 holes, sprites) is
    thresholded back to hard edges.
  * Every output is shrunk back and compared with its source. A GPU shared
    with a running game now and then hands back a blank image or another
    file's; those are upscaled again.
Textures smaller than --min-size or of a single colour are left out: the
game then uses its own.

Finished outputs are skipped on the next run, so a run can be stopped and
resumed and new dumps added later. upscale_manifest.json in the output
records the method each file was made with: change a rule or an override and
only the textures it touches are made again.
"""
import argparse
import fnmatch
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile

import numpy as np
from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
ESRGAN = os.path.join(HERE, "realesrgan", "realesrgan-ncnn-vulkan.exe")
MODELS = os.path.join(HERE, "models")
MANIFEST = "upscale_manifest.json"
LEGACY_METHOD = "esrgan:realesrgan-x4plus-anime"    # outputs made before the manifest
MAX_DRIFT = 48      # mean colour difference (0-255) past which an output is
                    # taken for another image; models themselves stay under 45
NONE = " (single colour, none made)"
KEY_RE = re.compile(r"_([0-9A-Fa-f]{16})\.png$")


# ── Sources, rules and overrides ─────────────────────────────────────────

def find_sources(srcs, include, min_size):
    """(source root, relative path) of every texture PNG to upscale; the
    first source with a key wins."""
    out, seen = [], set()
    for src in srcs:
        for dp, _, fns in os.walk(src):
            for fn in sorted(fns):
                m = KEY_RE.search(fn)
                if not m or m.group(1).upper() in seen:
                    continue
                rel = os.path.relpath(os.path.join(dp, fn), src).replace("\\", "/")
                if include and not any(fnmatch.fnmatch(rel, pat) for pat in include):
                    continue
                try:
                    w, h = (int(v) for v in fn.split("_")[0].split("x"))
                except ValueError:
                    w = h = min_size
                if min(w, h) < min_size:
                    continue
                seen.add(m.group(1).upper())
                out.append((src, rel))
    return out


def load_rules(path):
    """[(pattern, method)] from a rules file: '<pattern> <method>' lines."""
    rules = []
    with open(path, encoding="utf-8") as f:
        for n, line in enumerate(f, 1):
            line = line.split("#", 1)[0].strip()
            if not line:
                continue
            parts = line.split(None, 1)
            if len(parts) != 2:
                sys.exit("%s:%d: want '<pattern> <method>'" % (path, n))
            rules.append((parts[0], normalise(parts[1])))
    return rules


def normalise(method):
    return " + ".join(s.strip() for s in method.split("+") if s.strip())


def method_for(rel, rules):
    for pat, method in rules:
        if fnmatch.fnmatch(rel, pat):
            return method
    return LEGACY_METHOD


def find_overrides(folder):
    """key -> path of each hand-made replacement in `folder`."""
    out = {}
    if folder and os.path.isdir(folder):
        for dp, _, fns in os.walk(folder):
            for fn in fns:
                m = KEY_RE.search(fn)
                if m:
                    out[m.group(1).upper()] = os.path.join(dp, fn)
    return out


# ── Image preparation ────────────────────────────────────────────────────

def bleed(rgb, alpha, passes=64):
    """Fills the colour of transparent texels from their opaque neighbours."""
    known = alpha > 0
    if known.all() or not known.any():
        return rgb
    rgb = rgb.astype(np.float32)
    acc = rgb * known[..., None]
    for _ in range(passes):
        if known.all():
            break
        s = np.zeros_like(acc)
        n = np.zeros(known.shape, np.float32)
        for dy, dx in ((0, 1), (0, -1), (1, 0), (-1, 0), (1, 1), (1, -1), (-1, 1), (-1, -1)):
            s += np.roll(acc, (dy, dx), (0, 1))
            n += np.roll(known, (dy, dx), (0, 1))
        grow = (~known) & (n > 0)
        acc[grow] = s[grow] / n[grow][:, None]
        known = known | grow
    if not known.all():
        acc[~known] = acc[known].mean(axis=0)
    return np.clip(acc + 0.5, 0, 255).astype(np.uint8)


def upscale_alpha(alpha, tw, th):
    """Alpha at the output size: Lanczos, thresholded where the original is
    cut-out (only 0 and 255)."""
    if (alpha == 255).all():
        return np.full((th, tw), 255, np.uint8)
    out = np.asarray(Image.fromarray(alpha, "L").resize((tw, th), Image.LANCZOS))
    if ((alpha == 0) | (alpha == 255)).all():
        out = np.where(out >= 128, 255, 0).astype(np.uint8)
    return out


def pad_amount(w, h):
    return max(4, min(w, h) // 8)


def tiles(a, axis):
    """Whether the texture continues across its edges along `axis` (0: top to
    bottom, 1: left to right): its first and last rows differ no more than
    neighbouring rows do inside it. A tiling texture is padded with its own
    opposite edge; anything else (atlases, sprites, signs) with its edge
    repeated, so the model never blends in the far side of the image."""
    a = a.astype(np.int16)
    first, last = np.take(a, 0, axis), np.take(a, -1, axis)
    edge = np.abs(first - last).mean()
    inner = np.abs(np.diff(a, axis=axis)).mean()
    return edge <= 2.0 * inner + 2.0


def pad(img, p, wrap_v, wrap_h):
    extra = ((0, 0),) * (img.ndim - 2)
    img = np.pad(img, ((p, p), (0, 0)) + extra, mode="wrap" if wrap_v else "edge")
    return np.pad(img, ((0, 0), (p, p)) + extra, mode="wrap" if wrap_h else "edge")


class Job:
    def __init__(self, src, rel, out_root, scale, method):
        self.src, self.rel = src, rel
        self.out = os.path.join(out_root, rel)
        self.scale = scale
        self.method = method

    def prepare(self):
        """Loads and pads the colour; False for a single-colour texture."""
        a = np.asarray(Image.open(os.path.join(self.src, self.rel)).convert("RGBA"))
        self.h, self.w = a.shape[:2]
        if (a == a[0, 0]).all():
            return False
        self.alpha = a[..., 3]
        filled = bleed(a[..., :3], self.alpha)
        self.ref = filled.astype(np.float32)
        self.pad = pad_amount(self.w, self.h)
        self.img = pad(filled, self.pad, tiles(a, 0), tiles(a, 1))
        return True

    def finish(self, img, total_scale):
        """Writes the output from the upscaled padded colour; False if it is
        not this texture (see the module notes)."""
        p = self.pad * total_scale
        rgb = Image.fromarray(img[p:img.shape[0] - p, p:img.shape[1] - p], "RGB")
        tw, th = self.w * self.scale, self.h * self.scale
        if rgb.size != (tw, th):
            rgb = rgb.resize((tw, th), Image.LANCZOS)
        back = np.asarray(rgb.resize((self.w, self.h), Image.BOX)).astype(np.float32)
        seen = self.alpha > 0
        if seen.any() and np.abs(back - self.ref)[seen].mean() > MAX_DRIFT:
            return False
        out = np.dstack([np.asarray(rgb), upscale_alpha(self.alpha, tw, th)])
        save_png(out, self.out)
        return True


def save_png(rgba, path):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    tmp = path + ".tmp.png"
    Image.fromarray(rgba, "RGBA").save(tmp, optimize=False)
    os.replace(tmp, path)


# ── Upscalers ────────────────────────────────────────────────────────────

class Upscalers:
    """Runs one step of a method over a list of RGB arrays."""

    def __init__(self, args):
        self.args = args
        self.torch_models = {}

    def run(self, step, imgs):
        """(upscaled images, scale of the step)."""
        if step == "lanczos":
            return [np.asarray(Image.fromarray(i).resize(
                (i.shape[1] * 4, i.shape[0] * 4), Image.LANCZOS)) for i in imgs], 4
        if step.startswith("esrgan:"):
            return self.esrgan(step[7:], imgs), 4
        return self.torch(step, imgs)

    def esrgan(self, model, imgs):
        if not os.path.exists(ESRGAN):
            sys.exit("missing %s\nDownload realesrgan-ncnn-vulkan (Real-ESRGAN releases, "
                     "v0.2.5.0, Windows) and unpack it into tools/realesrgan." % ESRGAN)
        with tempfile.TemporaryDirectory(prefix="jsrf_up_") as tmp:
            stage, up = os.path.join(tmp, "in"), os.path.join(tmp, "out")
            os.makedirs(stage)
            os.makedirs(up)
            for n, img in enumerate(imgs):
                Image.fromarray(img).save(os.path.join(stage, "%06d.png" % n))
            cmd = [ESRGAN, "-i", stage, "-o", up, "-n", model, "-s", "4", "-f", "png"]
            if self.args.gpu is not None:
                cmd += ["-g", str(self.args.gpu)]
            if self.args.tile:
                cmd += ["-t", str(self.args.tile)]
            r = subprocess.run(cmd, cwd=os.path.dirname(ESRGAN), capture_output=True, text=True)
            if r.returncode != 0:
                sys.exit("realesrgan failed (%d):\n%s" % (r.returncode, r.stderr[-2000:]))
            return [np.asarray(Image.open(os.path.join(up, "%06d.png" % n)).convert("RGB"))
                    for n in range(len(imgs))]

    def torch_model(self, name):
        if name in self.torch_models:
            return self.torch_models[name]
        path = None
        for ext in (".safetensors", ".pth", ".pt", ".ckpt"):
            if os.path.exists(os.path.join(MODELS, name + ext)):
                path = os.path.join(MODELS, name + ext)
                break
        if not path:
            sys.exit("unknown step '%s': not lanczos, esrgan:<model>, or a model in %s"
                     % (name, MODELS))
        try:
            import torch
            import spandrel
        except ImportError:
            sys.exit("step '%s' needs PyTorch and spandrel: run this script with "
                     "tools/.venv/Scripts/python (see tools/setup_venv.txt)" % name)
        # spandrel unpickles .pth files with torch.load(weights_only=True), so a
        # downloaded model can hold tensors only, not code.
        desc = spandrel.ModelLoader().load_from_file(path)
        dev = "cuda" if torch.cuda.is_available() else "cpu"
        half = dev == "cuda" and desc.supports_half
        desc.to(dev).eval()
        if half:
            desc.half()
        self.torch_models[name] = (desc, dev, half)
        return self.torch_models[name]

    @staticmethod
    def forward(desc, x):
        """desc(x), once more without cuDNN if cuDNN fails (it now and then
        does, transiently, on this GPU)."""
        import torch
        try:
            return desc(x)
        except RuntimeError as e:
            if "cuDNN" not in str(e) and "CUDNN" not in str(e):
                raise
            torch.cuda.empty_cache()
            torch.backends.cudnn.enabled = False
            try:
                return desc(x)
            finally:
                torch.backends.cudnn.enabled = True

    def torch(self, name, imgs):
        import torch
        desc, dev, half = self.torch_model(name)
        s = desc.scale
        tile, ov = self.args.tile or 256, 16
        out = []
        with torch.inference_mode():
            for img in imgs:
                h, w = img.shape[:2]
                x = torch.from_numpy(np.ascontiguousarray(img)).permute(2, 0, 1)[None]
                x = x.to(dev, torch.float16 if half else torch.float32) / 255.0
                y = torch.zeros((1, 3, h * s, w * s), dtype=x.dtype, device=dev)
                # Tiles with an overlap whose edges are thrown away, so the
                # seams between tiles never show.
                for ty in range(0, h, tile):
                    for tx in range(0, w, tile):
                        y0, x0 = max(ty - ov, 0), max(tx - ov, 0)
                        y1, x1 = min(ty + tile + ov, h), min(tx + tile + ov, w)
                        r = self.forward(desc, x[..., y0:y1, x0:x1])
                        ey, ex = min(ty + tile, h), min(tx + tile, w)
                        y[..., ty * s:ey * s, tx * s:ex * s] = \
                            r[..., (ty - y0) * s:(ey - y0) * s, (tx - x0) * s:(ex - x0) * s]
                out.append((y[0].float().clamp(0, 1) * 255 + 0.5).byte()
                           .permute(1, 2, 0).cpu().numpy())
        return out, s


def run_method(jobs, method, ups):
    """Runs `method` over prepared jobs: (written, came back wrong)."""
    imgs, total = [j.img for j in jobs], 1
    for step in method.split(" + "):
        imgs, s = ups.run(step, imgs)
        total *= s
    done, wrong = 0, []
    for job, img in zip(jobs, imgs):
        if job.finish(img, total):
            done += 1
        else:
            wrong.append(job)
    return done, wrong


# ── Comparison sheet ─────────────────────────────────────────────────────

def compare(args, ups):
    """One sheet per texture: the original and every method in --methods."""
    methods = [normalise(m) for m in args.methods]
    srcs = find_sources(args.src, args.compare, args.min_size)
    os.makedirs(args.out, exist_ok=True)
    for src, rel in srcs:
        job = Job(src, rel, args.out, 4, "")
        if not job.prepare():
            continue
        tiles_ = [("original", np.asarray(Image.open(os.path.join(src, rel)).convert("RGBA")
                                          .resize((job.w * 4, job.h * 4), Image.NEAREST)))]
        for m in methods:
            imgs, total = [job.img], 1
            for step in m.split(" + "):
                imgs, s = ups.run(step, imgs)
                total *= s
            p = job.pad * total
            rgb = Image.fromarray(imgs[0][p:imgs[0].shape[0] - p, p:imgs[0].shape[1] - p])
            rgb = rgb.resize((job.w * 4, job.h * 4), Image.LANCZOS)
            tiles_.append((m, np.dstack([np.asarray(rgb),
                                         upscale_alpha(job.alpha, job.w * 4, job.h * 4)])))
        cw, ch = tiles_[0][1].shape[1], tiles_[0][1].shape[0]
        cols = min(3, len(tiles_))
        rows = (len(tiles_) + cols - 1) // cols
        sheet = Image.new("RGB", (cw * cols, (ch + 18) * rows), (40, 40, 40))
        d = ImageDraw.Draw(sheet)
        for n, (label, img) in enumerate(tiles_):
            x, y = (n % cols) * cw, (n // cols) * (ch + 18)
            bg = Image.new("RGBA", (cw, ch), (70, 100, 70, 255))
            bg.alpha_composite(Image.fromarray(img, "RGBA"))
            sheet.paste(bg.convert("RGB"), (x, y + 18))
            d.text((x + 4, y + 3), label, fill=(255, 255, 255))
        name = rel.replace("/", "__")
        sheet.save(os.path.join(args.out, name))
        print("  %s" % os.path.join(args.out, name))


# ── Main ─────────────────────────────────────────────────────────────────

def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--src", nargs="+", default=[os.path.join(ROOT, "texture_extract")],
                    help="folders of <w>x<h>_<key>.png (default texture_extract)")
    ap.add_argument("--out", default=os.path.join(ROOT, "texture_packs", "hd"))
    ap.add_argument("--rules", default=os.path.join(HERE, "upscale_rules.txt"),
                    help="which method each texture gets (default tools/upscale_rules.txt)")
    ap.add_argument("--method", help="one method for every texture, in place of --rules")
    ap.add_argument("--overrides", default=os.path.join(ROOT, "texture_overrides"),
                    help="hand-made replacements, used as they are (default texture_overrides)")
    ap.add_argument("--scale", type=int, default=4, choices=(2, 3, 4),
                    help="output size as a multiple of the original (default 4)")
    ap.add_argument("--include", nargs="*", default=[],
                    help="only paths matching these patterns, e.g. 'Disp/*' 'Stage/Stg10*'")
    ap.add_argument("--min-size", type=int, default=16,
                    help="leave out textures smaller than this (default 16)")
    ap.add_argument("--max-out", type=int, default=4096,
                    help="largest output side; bigger textures get a smaller scale")
    ap.add_argument("--batch", type=int, default=64, help="textures per upscaler run")
    ap.add_argument("--gpu", type=int, help="Vulkan GPU index for realesrgan")
    ap.add_argument("--tile", type=int, help="tile size (lower it if graphics memory runs out)")
    ap.add_argument("--edit", nargs="+", metavar="PATTERN",
                    help="copy these textures' upscales into --overrides to paint over "
                         "by hand (the original goes beside each, as *.orig.png)")
    ap.add_argument("--compare", nargs="+", metavar="PATTERN",
                    help="write a sheet per matching texture comparing --methods into --out")
    ap.add_argument("--methods", nargs="+", default=[
        "lanczos", "esrgan:realesrgan-x4plus-anime", "esrgan:realesr-animevideov3-x4",
        "4xHDcube3_500k", "1x-DXTDecompressor-Source-V3 + 4xHDcube3_500k",
        "4xHDcubeDigital-A"], help="methods for --compare")
    args = ap.parse_args()
    ups = Upscalers(args)

    if args.compare:
        compare(args, ups)
        return
    if args.edit:
        for src, rel in find_sources(args.src, args.edit, 1):
            dst = os.path.join(args.overrides, rel)
            if os.path.exists(dst):
                print("  already there: %s" % dst)
                continue
            have = os.path.join(args.out, rel)
            os.makedirs(os.path.dirname(dst), exist_ok=True)
            shutil.copyfile(have if os.path.exists(have) else os.path.join(src, rel), dst)
            # The original beside it, for reference; its name does not end
            # in _<key>.png, so the pack never picks it up.
            shutil.copyfile(os.path.join(src, rel), dst[:-4] + ".orig.png")
            print("  %s" % dst)
        return

    rules = [("*", normalise(args.method))] if args.method else load_rules(args.rules)
    overrides = find_overrides(args.overrides)
    man_path = os.path.join(args.out, MANIFEST)
    manifest = {}
    if os.path.exists(man_path):
        with open(man_path, encoding="utf-8") as f:
            manifest = json.load(f)

    def record(rel, method):
        manifest[rel] = method
        os.makedirs(args.out, exist_ok=True)
        with open(man_path + ".tmp", "w", encoding="utf-8") as f:
            json.dump(manifest, f, indent=0, sort_keys=True)
        os.replace(man_path + ".tmp", man_path)

    # Hand-made overrides first: copied as they are.
    used = set()
    todo = []
    for src, rel in find_sources(args.src, args.include, args.min_size):
        key = KEY_RE.search(rel).group(1).upper()
        out = os.path.join(args.out, rel)
        if key in overrides:
            used.add(key)
            tag = "override:%d" % os.path.getmtime(overrides[key])
            if manifest.get(rel) != tag or not os.path.exists(out):
                save_png(np.asarray(Image.open(overrides[key]).convert("RGBA")), out)
                record(rel, tag)
                print("  override %s" % rel)
            continue
        w = int(os.path.basename(rel).split("x")[0])
        scale = args.scale
        while scale > 1 and w * scale > args.max_out:
            scale -= 1
        if scale < 2:
            continue
        method = method_for(rel, rules)
        made = manifest.get(rel, LEGACY_METHOD if os.path.exists(out) else None)
        if made == method + NONE or (made == method and os.path.exists(out)):
            continue
        todo.append(Job(src, rel, args.out, scale, method))
    for key, path in overrides.items():
        # Overrides for textures no source has (composed at run time, say).
        if key not in used and not args.include:
            out = os.path.join(args.out, "_overrides", os.path.basename(path))
            if not os.path.exists(out) or os.path.getmtime(out) < os.path.getmtime(path):
                save_png(np.asarray(Image.open(path).convert("RGBA")), out)

    print("%d textures to upscale into %s (x%d)" % (len(todo), args.out, args.scale))
    by_method = {}
    for job in todo:
        by_method.setdefault(job.method, []).append(job)
    done = skipped = 0
    failed = []
    for method, jobs in by_method.items():
        print(" %s: %d" % (method, len(jobs)), flush=True)
        for b in range(0, len(jobs), args.batch):
            ready = []
            for job in jobs[b:b + args.batch]:
                try:
                    if job.prepare():
                        ready.append(job)
                    else:
                        skipped += 1
                        record(job.rel, job.method + NONE)  # single colour: none wanted
                        if os.path.exists(job.out):
                            os.remove(job.out)
                except OSError as e:
                    print("  skip %s: %s" % (job.rel, e))
            if not ready:
                continue
            d, wrong = run_method(ready, method, ups)
            for attempt in range(3):
                if not wrong:
                    break
                print("  %d came back wrong from the upscaler, again one at a time" % len(wrong))
                retry, wrong = wrong, []
                for job in retry:
                    d2, w2 = run_method([job], method, ups)
                    d, wrong = d + d2, wrong + w2
            done += d
            for job in ready:
                if job not in wrong:
                    record(job.rel, job.method)
            failed += wrong
            print("  %d / %d" % (min(b + args.batch, len(jobs)), len(jobs)), flush=True)
    for job in failed:
        print("  failed (wrong every time): %s" % job.rel)
    print("done: %d upscaled, %d single-colour left out, %d failed"
          % (done, skipped, len(failed)))
    if failed:
        sys.exit(1)


if __name__ == "__main__":
    main()
