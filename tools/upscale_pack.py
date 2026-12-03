#!/usr/bin/env python3
"""Build a texture pack by AI-upscaling extracted or dumped textures.

    py -3 tools/upscale_pack.py                         # texture_extract -> texture_packs/hd
    py -3 tools/upscale_pack.py --include "Disp/*" "Title/*"    # menus and HUD only
    py -3 tools/upscale_pack.py --scale 2 --out texture_packs/hd2x
    py -3 tools/upscale_pack.py --src texture_dump      # textures dumped while playing

Sources are folders of PNGs named <w>x<h>_<key>.png, as written by
`jsrf_recomp.exe --extract-textures` and RECOMP_GPU_TEX_DUMP. The output keeps
each file's relative path and name, so it is a texture pack as it stands:
point jsrf.ini at it ([graphics] texture_pack = texture_packs/hd).

The upscaler is Real-ESRGAN's portable Vulkan build
(tools/realesrgan/realesrgan-ncnn-vulkan.exe, from
github.com/xinntao/Real-ESRGAN/releases v0.2.5.0). --upscaler lanczos runs
the same pipeline without it (to test, or as a plain resize).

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
  * Alpha is resized with Lanczos, not the model: fed a grey image the model
    invents detail and fills in fine cut-outs (fences, grates). Cut-out alpha
    (only fully transparent or fully opaque texels: DXT1 holes, sprites) is
    thresholded back to hard edges.
  * The model is always x4; another --scale resizes its output down with
    Lanczos, which looks better than a x2 model.
Textures smaller than --min-size or of a single colour are left out: the
game then uses its own.

Finished outputs are skipped on the next run, so a run can be stopped and
resumed, and new dumps added later.
"""
import argparse
import fnmatch
import os
import shutil
import subprocess
import sys
import tempfile

import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
ESRGAN = os.path.join(HERE, "realesrgan", "realesrgan-ncnn-vulkan.exe")
MODEL_SCALE = 4
MAX_DRIFT = 48      # mean colour difference (0-255) past which an output is
                    # taken for another image; the model itself stays under 45


def find_sources(srcs, include, min_size):
    """(source root, relative path) of every texture PNG to upscale."""
    out = []
    for src in srcs:
        for dp, _, fns in os.walk(src):
            for fn in fns:
                if not fn.lower().endswith(".png"):
                    continue
                rel = os.path.relpath(os.path.join(dp, fn), src).replace("\\", "/")
                stem = fn[:-4]
                if len(stem) < 17 or stem[-17] != "_":
                    continue
                if include and not any(fnmatch.fnmatch(rel, pat) for pat in include):
                    continue
                try:
                    w, h = (int(v) for v in stem.split("_")[0].split("x"))
                except ValueError:
                    w = h = min_size
                if min(w, h) < min_size:
                    continue
                out.append((src, rel))
    return out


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
    def __init__(self, src, rel, out_root, scale):
        self.src, self.rel = src, rel
        self.out = os.path.join(out_root, rel)
        self.scale = scale

    def prepare(self, stage_dir, idx):
        im = Image.open(os.path.join(self.src, self.rel)).convert("RGBA")
        a = np.asarray(im)
        self.w, self.h = im.size
        rgb, alpha = a[..., :3], a[..., 3]
        if (a == a[0, 0]).all():
            return False                                    # one colour
        p = self.pad = pad_amount(self.w, self.h)
        wv, wh = tiles(a, 0), tiles(a, 1)
        filled = bleed(rgb, alpha)
        self.ref = filled.astype(np.float32)
        rgb = pad(filled, p, wv, wh)
        self.rgb_in = os.path.join(stage_dir, "%06d_c.png" % idx)
        Image.fromarray(rgb, "RGB").save(self.rgb_in)
        self.alpha = alpha
        return True

    def finish(self, up_dir):
        """Writes the output; False if what the upscaler gave back is not this
        texture. Now and then, with the GPU busy elsewhere, it returns a blank
        image or another file's, so each output is shrunk back to the
        original's size and compared with it."""
        def load(path):
            im = Image.open(os.path.join(up_dir, os.path.basename(path)))
            p = self.pad * MODEL_SCALE
            return im.crop((p, p, im.width - p, im.height - p))
        tw, th = self.w * self.scale, self.h * self.scale
        rgb = load(self.rgb_in).convert("RGB")
        back = np.asarray(rgb.resize((self.w, self.h), Image.BOX)).astype(np.float32)
        seen = self.alpha > 0
        if seen.any() and np.abs(back - self.ref)[seen].mean() > MAX_DRIFT:
            return False
        if rgb.size != (tw, th):
            rgb = rgb.resize((tw, th), Image.LANCZOS)
        alpha = upscale_alpha(self.alpha, tw, th)
        out = np.dstack([np.asarray(rgb), alpha])
        os.makedirs(os.path.dirname(self.out), exist_ok=True)
        tmp = self.out + ".tmp.png"
        Image.fromarray(out, "RGBA").save(tmp, optimize=False)
        os.replace(tmp, self.out)
        return True


def upscale_dir(stage, up, args):
    if args.upscaler == "lanczos":
        for fn in os.listdir(stage):
            im = Image.open(os.path.join(stage, fn))
            im.resize((im.width * MODEL_SCALE, im.height * MODEL_SCALE),
                      Image.LANCZOS).save(os.path.join(up, fn))
        return
    cmd = [ESRGAN, "-i", stage, "-o", up, "-n", args.model, "-s", str(MODEL_SCALE),
           "-f", "png"]
    if args.gpu is not None:
        cmd += ["-g", str(args.gpu)]
    if args.tile:
        cmd += ["-t", str(args.tile)]
    r = subprocess.run(cmd, cwd=os.path.dirname(ESRGAN), capture_output=True, text=True)
    if r.returncode != 0:
        sys.exit("realesrgan failed (%d):\n%s" % (r.returncode, r.stderr[-2000:]))


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--src", nargs="+", default=[os.path.join(ROOT, "texture_extract")],
                    help="folders of <w>x<h>_<key>.png (default texture_extract)")
    ap.add_argument("--out", default=os.path.join(ROOT, "texture_packs", "hd"))
    ap.add_argument("--scale", type=int, default=4, choices=(2, 3, 4),
                    help="output size as a multiple of the original (default 4)")
    ap.add_argument("--model", default="realesrgan-x4plus-anime",
                    choices=("realesrgan-x4plus-anime", "realesrgan-x4plus",
                             "realesr-animevideov3-x4"),
                    help="x4plus-anime suits JSRF's flat, outlined art (default); "
                         "x4plus is the general model")
    ap.add_argument("--upscaler", default="esrgan", choices=("esrgan", "lanczos"))
    ap.add_argument("--include", nargs="*", default=[],
                    help="only paths matching these patterns, e.g. 'Disp/*' 'Stage/Stg10*'")
    ap.add_argument("--min-size", type=int, default=16,
                    help="leave out textures smaller than this (default 16)")
    ap.add_argument("--max-out", type=int, default=4096,
                    help="largest output side; bigger textures get a smaller scale")
    ap.add_argument("--batch", type=int, default=64, help="textures per upscaler run")
    ap.add_argument("--gpu", type=int, help="Vulkan GPU index for realesrgan")
    ap.add_argument("--tile", type=int, help="realesrgan tile size (lower it if VRAM runs out)")
    args = ap.parse_args()

    if args.upscaler == "esrgan" and not os.path.exists(ESRGAN):
        sys.exit("missing %s\nDownload realesrgan-ncnn-vulkan (Real-ESRGAN releases, v0.2.5.0, "
                 "Windows) and unpack it into tools/realesrgan, or use --upscaler lanczos."
                 % ESRGAN)
    todo = []
    for src, rel in find_sources(args.src, args.include, args.min_size):
        w = int(os.path.basename(rel).split("x")[0])
        scale = args.scale
        while scale > 1 and w * scale > args.max_out:
            scale -= 1
        if scale < 2:
            continue
        job = Job(src, rel, args.out, scale)
        if not os.path.exists(job.out):
            todo.append(job)
    print("%d textures to upscale into %s (x%d, %s)" % (
        len(todo), args.out, args.scale,
        args.model if args.upscaler == "esrgan" else "lanczos"))

    done = skipped = 0
    wrong = []
    for b in range(0, len(todo), args.batch):
        d, s, f = run_batch(todo[b:b + args.batch], args)
        done, skipped, wrong = done + d, skipped + s, wrong + f
        print("  %d / %d" % (min(b + args.batch, len(todo)), len(todo)), flush=True)
    for attempt in range(3):
        if not wrong:
            break
        print("  %d came back wrong from the upscaler, again one at a time" % len(wrong))
        retry, wrong = wrong, []
        for job in retry:
            d, _, f = run_batch([job], args)
            done, wrong = done + d, wrong + f
    for job in wrong:
        print("  failed (wrong every time): %s" % job.rel)
    print("done: %d upscaled, %d single-colour left out, %d failed" % (done, skipped, len(wrong)))
    if wrong:
        sys.exit(1)


def run_batch(batch, args):
    """Upscales one batch: (written, single-colour, came back wrong)."""
    done = skipped = 0
    wrong = []
    with tempfile.TemporaryDirectory(prefix="jsrf_up_") as tmp:
        stage, up = os.path.join(tmp, "in"), os.path.join(tmp, "out")
        os.makedirs(stage)
        os.makedirs(up)
        ready = []
        for i, job in enumerate(batch):
            try:
                if job.prepare(stage, i):
                    ready.append(job)
                else:
                    skipped += 1
            except OSError as e:
                print("  skip %s: %s" % (job.rel, e))
        if ready:
            upscale_dir(stage, up, args)
            for job in ready:
                if job.finish(up):
                    done += 1
                else:
                    wrong.append(job)
    return done, skipped, wrong


if __name__ == "__main__":
    main()
