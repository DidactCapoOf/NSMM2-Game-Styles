"""Upscale PNG textures x4 with Real-ESRGAN (ncnn, CPU), keeping the alpha channel.

usage: python3 upscale.py <model.param> <in.png> <out.png>
The colour goes through the network (on edges padded by repetition, so tiles stay seamless at the border); alpha is
scaled with Lanczos. Fully transparent pixels get the colour of their nearest opaque neighbours first, so dark
fringes from transparent black do not bleed into the edges.
"""
import sys

import ncnn
import numpy as np
from PIL import Image, ImageFilter

PAD = 8


def bleed(rgba):
    """Fill the colour of transparent pixels from their neighbours (a few dilations)."""
    a = rgba[..., 3] > 0
    rgb = rgba[..., :3].astype(np.float32)
    if a.all() or not a.any():
        return rgba[..., :3]
    filled = a.copy()
    for _ in range(16):
        acc = np.zeros_like(rgb)
        cnt = np.zeros(a.shape, np.float32)
        for dy, dx in ((0, 1), (0, -1), (1, 0), (-1, 0)):
            m = np.roll(filled, (dy, dx), (0, 1))
            acc += np.roll(rgb, (dy, dx), (0, 1)) * m[..., None]
            cnt += m
        new = ~filled & (cnt > 0)
        rgb[new] = acc[new] / cnt[new][:, None]
        filled |= new
        if filled.all():
            break
    return rgb.clip(0, 255).astype(np.uint8)


def run(param, img):
    net = ncnn.Net()
    net.opt.use_vulkan_compute = False
    net.opt.num_threads = 2
    net.load_param(param)
    net.load_model(param[:-6] + '.bin')
    rgba = np.array(img.convert('RGBA'))
    rgb = np.pad(bleed(rgba), ((PAD, PAD), (PAD, PAD), (0, 0)), mode='edge')
    x = (rgb.astype(np.float32) / 255.0).transpose(2, 0, 1).copy()
    ex = net.create_extractor()
    ex.input('data', ncnn.Mat(x))
    _, out = ex.extract('output')
    y = (np.array(out).transpose(1, 2, 0).clip(0, 1) * 255 + 0.5).astype(np.uint8)
    s = y.shape[0] // rgb.shape[0]
    y = y[PAD * s:-PAD * s, PAD * s:-PAD * s]
    alpha = Image.fromarray(rgba[..., 3]).resize((y.shape[1], y.shape[0]), Image.LANCZOS)
    return Image.fromarray(np.dstack([y, np.array(alpha)]), 'RGBA')


if __name__ == '__main__':
    run(sys.argv[1], Image.open(sys.argv[2])).save(sys.argv[3])
