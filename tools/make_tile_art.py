"""Etchez's Sounds mode tile (270 x 110) and Track Edit icon (64 x 64): the red toy, its glass, its two white knobs."""
import os
import sys

import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import toy_geom as G  # noqa: E402

OUT = os.path.join(HERE, "..", "browser_images")
S = 4
GOLD, INK = (240, 194, 90), (17, 25, 19)


def grad(w, h, a, b):
    t = np.linspace(0, 1, h)[:, None, None]
    return Image.fromarray(np.broadcast_to(np.array(a) * (1 - t) + np.array(b) * t, (h, w, 3)).astype(np.uint8)).convert("RGBA")


def tile():
    w, h = 270 * S, 110 * S
    im = grad(w, h, (226, 34, 36), (160, 12, 18))
    d = ImageDraw.Draw(im)
    q = (30 * S, 9 * S, 240 * S, 87 * S)
    d.rounded_rectangle([q[0] - 10, q[1] - 10, q[2] + 10, q[3] + 10], 11 * S, fill=(112, 8, 12))
    m = Image.new("L", (q[2] - q[0], q[3] - q[1]))
    ImageDraw.Draw(m).rounded_rectangle([0, 0, m.width - 1, m.height - 1], 8 * S, fill=255)
    im.paste(grad(m.width, m.height, (158, 173, 150), (122, 137, 117)), q[:2], m)
    f = ImageFont.truetype(os.path.join(HERE, "fonts", "SedgwickAveDisplay-Regular.ttf"), 78 * S)
    d.text((135 * S, 49 * S), "Etchez", font=f, fill=INK, anchor="mm", stroke_width=3, stroke_fill=INK)
    for stem, x in (("dialx_00", 22), ("dialy_30", 248)):
        k = Image.open(os.path.join(HERE, "chassis", "frames", stem + ".png")).convert("RGBA").resize((46 * S, 46 * S), Image.LANCZOS)
        a = Image.new("L", k.size)
        ImageDraw.Draw(a).ellipse([2.6 * S, 4 * S, 43.4 * S, 43.6 * S], fill=255)
        k.putalpha(a.filter(ImageFilter.GaussianBlur(S * 0.7)))
        im.alpha_composite(k, (int((x - 23) * S), 64 * S))
    im.resize((270, 110), Image.LANCZOS).convert("RGB").save(os.path.join(OUT, "soundsmode.png"))


def icon():
    s = 64 * S
    im = Image.new("RGBA", (s, s))
    m = Image.new("L", (s, s))
    ImageDraw.Draw(m).ellipse([S, S, s - S - 1, s - S - 1], fill=255)
    im.paste(grad(s, s, (228, 38, 38), (158, 12, 18)), (0, 0), m)
    d = ImageDraw.Draw(im)
    d.ellipse([S, S, s - S - 1, s - S - 1], outline=GOLD, width=int(2.4 * S))
    d.polygon([(21 * S, 13 * S), (52 * S, 32 * S), (21 * S, 51 * S)], fill=(255, 255, 255))
    im.resize((64, 64), Image.LANCZOS).save(os.path.join(OUT, "trackedit.png"))


tile(); icon()
