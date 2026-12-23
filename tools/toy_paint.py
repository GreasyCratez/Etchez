"""Paints what is printed on the red plastic (gold lettering, captions) and on the key caps: tools/chassis/print_*.png, 3 px per screen pixel."""
import os
import sys

from PIL import Image, ImageDraw, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import gc_mark  # noqa: E402
import toy_geom as G  # noqa: E402

S = 3
GOLD, CREAM, INK = (236, 188, 84), (250, 238, 214), (58, 20, 20)


def font(name, px):
    return ImageFont.truetype(os.path.join(HERE, "fonts", name), int(px * S))


def text(d, x, y, s, f, fill, anchor="mm", track=0.0):
    if not track:
        d.text((x * S, y * S), s, font=f, fill=fill, anchor=anchor)
        return
    w = sum(d.textlength(c, font=f) for c in s) + track * S * (len(s) - 1)
    cx = x * S - (w / 2 if anchor[0] == "m" else 0)
    for c in s:
        d.text((cx, y * S), c, font=f, fill=fill, anchor="l" + anchor[1])
        cx += d.textlength(c, font=f) + track * S


def face(page):
    im = Image.new("RGB", (G.W * S, G.H * S), G.RED)
    d = ImageDraw.Draw(im)
    small = font("BarlowSemiCondensed-SemiBold.ttf", 22)
    text(d, 640, 33, "Etchez", font("SedgwickAveDisplay-Regular.ttf", 40), GOLD)
    for x0, x1 in ((330, 562), (718, 950)):                     # hairlines either side of the name
        d.line([x0 * S, 33 * S, x1 * S, 33 * S], fill=GOLD, width=S)
    gc_mark.stamp(im, 96 * S, 18 * S, 84 * S, GOLD)
    text(d, 1186, 33, "draw a tune", small, GOLD, "rm")
    if page == "play":
        text(d, *(G.MINI_L[0], 593), "ECHO", small, CREAM)
        text(d, *(G.MINI_R[0], 593), "RHYTHM", small, CREAM)
        for (cx, cy), flip in ((G.DIAL_X, False), (G.DIAL_Y, True)):     # little arrows: which way each knob goes
            ax, ay = (cx + 88 if not flip else cx - 88), cy + 34
            if not flip:
                pts = [((ax - 15, ay), (ax + 15, ay)), ((ax - 15, ay), (ax - 9, ay - 5)), ((ax - 15, ay), (ax - 9, ay + 5)), ((ax + 15, ay), (ax + 9, ay - 5)), ((ax + 15, ay), (ax + 9, ay + 5))]
            else:
                pts = [((ax, ay - 15), (ax, ay + 15)), ((ax, ay - 15), (ax - 5, ay - 9)), ((ax, ay - 15), (ax + 5, ay - 9)), ((ax, ay + 15), (ax - 5, ay + 9)), ((ax, ay + 15), (ax + 5, ay + 9))]
            for a, b in pts:
                d.line([a[0] * S, a[1] * S, b[0] * S, b[1] * S], fill=CREAM, width=int(2.4 * S))
    im.save(os.path.join(HERE, "chassis", "print_%s.png" % page))


def cap(name, label):
    x0, y0, x1, y1 = G.KEYS[name]
    im = Image.new("RGB", ((x1 - x0) * S, (y1 - y0) * S), (238, 232, 218))
    d = ImageDraw.Draw(im)
    text(d, (x1 - x0) / 2 + (0 if name == "shake" else 13), (y1 - y0) / 2 + 1, label, font("ArchivoBlack-Regular.ttf", 24), INK, track=1.0)
    im.save(os.path.join(HERE, "chassis", "cap_%s.png" % name))


if __name__ == "__main__":
    for p in ("play", "big"):
        face(p)
    cap("game", "GAME"); cap("play", "PLAY"); cap("stop", "STOP"); cap("shake", "SHAKE!")
