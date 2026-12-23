#!/usr/bin/env python3
"""Etchez's skin: a red drawing toy with a grey LCD. PLAY (the toy), TUNE (key, chords, sounds), SCORES.

    python tools/make_skin.py build/params.json skins --preview docs/skin-preview

The plastic, the white knobs and the keys are Blender renders (tools/render_toy.py -> tools/chassis/). This script turns
the rendered screen floor into the grey glass, draws everything that lives on it and writes TUI.json and Q-Links.json.
The drawing is 768 small pictures, each showing two cells of the lattice (tools/toy_geom.py, src/EtchezTables.h).
"""
import argparse
import json
import math
import os
import shutil
import sys

import numpy as np
from PIL import Image, ImageDraw, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(os.environ.get("MPC_SDK") or os.path.join(HERE, "..", "..", ".."), "tools"))
from gen_ui import (Obj, obj, dump_json, entry, component_definition, action, knob_filmstrip_data,  # noqa: E402
                    button_data, knob_overlay_data, overlay_component)
import dotmatrix as dm  # noqa: E402
import gc_mark  # noqa: E402
import toy_geom as G  # noqa: E402

CH = os.path.join(HERE, "chassis")
ap = argparse.ArgumentParser()
ap.add_argument("params"); ap.add_argument("out"); ap.add_argument("--preview")
A = ap.parse_args()
P = json.load(open(A.params, encoding="utf-8"))["params"]
NAME = {p["name"]: p["index"] for p in P}
TILE, SPOT, SCORE, BARS, HID = NAME["Tile 1"], NAME["Dot 1"], NAME["Score 1"], NAME["Bars 1"], NAME["Best Digit 1"]
STATE, RUN = NAME["State"], NAME["Running"]
if len(P) != TILE + 770:                                    # the drawing, then STOP and its lamp
    sys.exit("make_skin: the plugin has %d parameters, the skin expects %d" % (len(P), TILE + 770))

GLASS_HI, GLASS_LO = (132, 146, 126), (110, 124, 106)      # the same glass as Quad Dreamz
INK, FAINT = (17, 25, 19), (17, 25, 19, 46)
AMBER = (255, 162, 26)
PAPER = (150, 164, 143)
TX = 10                                                     # a cell's inner margin
CW, CHH, GX, GY, CX0, CY0 = 270, 92, 16, 8, 76, 74          # TUNE's cells


def H(i): return "Parameter %d" % (NAME[i] if isinstance(i, str) else i)
def cond(i, n, p): return ["IndexedEnabling/%d/%d/%s" % (i, n, H(p))]
def argb(c, a=255): return "%02x%02x%02x%02x" % (a, *c[:3])
def rect(*q): return "%d %d %d %d" % q
def norm(i): return P[i]["default"]


ASSETS, tabs, kids, touch = {}, [], [], []
defs = {}
DEMO = {}                                                   # preview values (parameter -> 0..1)


def save(name, im):
    if name not in ASSETS:
        ASSETS[name] = im() if callable(im) else im
    return name


def value(i): return DEMO.get(i, norm(i))


def strip(frames):
    w, h = frames[0].size
    out = Image.new("RGBA", (w, h * len(frames)))
    for k, f in enumerate(frames):
        out.paste(f, (0, k * h))
    return out


# ---- widgets: each goes into the page and into `shown`, the list the previews are drawn from ------------------------------
shown = []


def put(name, typ, data, q, focus="No", invalid="Hide", remap=(), when=None, pic=None):
    kids.append(entry(name, typ, data, rect(*q), focus, invalid, "Always", remap=remap, invalidating=when))
    if pic:
        shown.append((pic, q, when))


def lamp(name, file, n, p, x, y, w, h, when=None):
    """A picture that follows a parameter."""
    p = NAME[p] if isinstance(p, str) else p
    put(name, "Image", obj(("version", 2), ("imageType", "FilmStrip"), ("colour", "0"), ("image", file), ("numFrames", n), ("handleName", H(p))),
        (x, y, w, h), when=when, pic=lambda: frame_of(file, n, p))


def still(name, file, x, y, w, h, when=None):
    put(name, "Image", obj(("version", 2), ("imageType", "Regular"), ("colour", "0"), ("image", file)), (x, y, w, h), invalid="Show", when=when,
        pic=lambda: ASSETS[file])


def key(name, p, q, on="clear.png", off="clear.png", idx=1, n=1, when=None):
    p = NAME[p]
    save("clear.png", lambda: Image.new("RGBA", (8, 8)))
    put(name, "Button", button_data(on, off, idx, n), q, "No", "Hide", [("Data", H(p))], when,
        pic=(lambda: ASSETS[on if (round(value(p) * (n - 1)) == idx if n > 1 else value(p) > 0.5) else off]) if on != "clear.png" else None)
    touch.append((len(tabs), name, q, when))


def frame_of(file, n, p):
    im = ASSETS[file]
    h = im.height // n
    k = int(round(value(p) * (n - 1)))
    return im.crop((0, k * h, im.width, (k + 1) * h))


def acts():
    return [action("Mouse Down", "Q-Link", "Data", ""), action("Double Click", "Show Overlay", "Data", "knob overlay"),
            action("Enter Pressed", "Show Overlay", "Data", "knob overlay")]


def focus(w, h, col):
    return entry("focus", "Focus", obj(("version", 1), ("backgroundColour", "10000000"), ("outlineColour", argb(col)), ("backgroundInset", 2.0),
                                       ("outlineThickness", 1.0)), "0 0 %d %d" % (w, h), "No", "Show", "WhenFocussed")


def label(size, just="right"):
    return obj(("version", 1), ("textStyle", obj(("version", 1), ("font", obj(("version", 1), ("name", "Titillium Web"), ("style", "SemiBold"),
               ("height", float(size)))), ("colour", argb(INK)), ("justification", just + " verticallyCentred"), ("case", "Original"))),
               ("type", "Value"), ("handleName", "Data"))


def knob(p, file, n, x, y, w, h, drag, val=None, ring=INK):
    """A film-strip knob in a component of its own: focus, Q-Link on touch, the MPC's big knob on a double tap."""
    i = NAME[p]
    cid = "%s knob %d" % (p.lower(), len(tabs) + 1)          # per page: Echo and Rhythm are on two pages and look different there
    assert cid not in defs, cid
    ch = [focus(w, h, ring), entry("knob", "Knob", knob_filmstrip_data(file, n, drag=drag), "0 0 %d %d" % (w, h), "No", "Show", "Always")]
    if val:
        ch.append(entry("value", "Label", label(27), rect(*val), "No", "Show", "Always"))
    defs[cid] = component_definition(acts(), ch, "00000000")

    def pic():
        im = frame_of(file, n, i).copy()
        if val:
            f = ImageFont.truetype(os.path.join(HERE, "fonts", "BarlowSemiCondensed-SemiBold.ttf"), 25)
            ImageDraw.Draw(im).text((val[0] + val[2], val[1] + val[3] / 2), P[i]["display"], font=f, fill=INK, anchor="rm")
        return im
    put(p, cid, obj(("version", 1), ("handleName", "Data")), (x, y, w, h), "Yes", "Hide", [("Data", H(i))], pic=pic)
    touch.append((len(tabs), p, (x, y, w, h), None))


# ---- the grey glass ---------------------------------------------------------------------------------------------------------
def page(plate, lcd):
    """The render with its white screen floor turned into the LCD's glass; the render's own light and shadows stay."""
    im = np.asarray(Image.open(os.path.join(CH, plate)).convert("RGB")).astype(np.float32)
    x0, y0, x1, y1 = lcd
    fl = im[y0:y1, x0:x1].mean(2)
    light = fl / np.median(fl)
    light = 1 + (light - 1) * np.where(light > 1, 0.45, 0.85)
    t = np.linspace(0, 1, y1 - y0)[:, None, None]
    glass = np.array(GLASS_HI, np.float32) * (1 - t) + np.array(GLASS_LO, np.float32) * t
    rng = np.random.default_rng(7)
    grain = rng.normal(0, 1.5, fl.shape) + np.where(rng.random(fl.shape) > 0.985, rng.normal(4, 3, fl.shape), 0)      # powder on the glass
    # the render's rounded corners: keep the plastic where the picture is still red
    px = im[y0:y1, x0:x1]
    red = np.clip((px[..., 0] - px[..., 1] - 18) / 22, 0, 1)[..., None]
    im[y0:y1, x0:x1] = (glass * light[..., None] + grain[..., None]) * (1 - red) + px * red
    return Image.fromarray(np.clip(im, 0, 255).astype(np.uint8))


def text(im, x, y, s, pitch=3, col=INK, mid=False, right=False):
    x -= dm.width(s, pitch) // 2 if mid else (dm.width(s, pitch) if right else 0)
    lay = Image.new("RGBA", im.size, tuple(col[:3]) + (0,))
    dm.draw(ImageDraw.Draw(lay), x, y, s, col, pitch)
    if im.mode == "RGB":
        im.paste(lay, (0, 0), lay)
    else:
        im.alpha_composite(lay)


def words(items, w, pitch=4, mid=False, right=False):
    """One frame per text, dot-matrix."""
    out = []
    for s in items:
        f = Image.new("RGBA", (w, 7 * pitch))
        if s:
            text(f, w // 2 if mid else (w if right else 0), 0, s, pitch, INK, mid, right)
        out.append(f)
    return strip(out)


def digits(pitch): return save("digit%d.png" % pitch, lambda: words([str(i) for i in range(10)] + [""], 5 * pitch, pitch))


# ---- the pencil line -----------------------------------------------------------------------------------------------------------
def seg(w, h, a, b, half):
    y, x = np.mgrid[:h, :w].astype(np.float32) + 0.5
    ax, ay, bx, by = *a, *b
    t = np.clip(((x - ax) * (bx - ax) + (y - ay) * (by - ay)) / max(1e-6, (bx - ax) ** 2 + (by - ay) ** 2), 0, 1)
    return np.clip(half + 0.5 - np.hypot(x - ax - t * (bx - ax), y - ay - t * (by - ay)), 0, 1)


TW, TH, TM = 2 * G.STEP + 4, G.STEP + 3, 2.0


def tiles():
    s = G.STEP
    edges = []
    for c in (0, 1):
        x = TM + c * s
        edges += [((x, TM), (x + s, TM)), ((x, TM), (x, TM + s)), ((x, TM), (x + s, TM + s)), ((x, TM + s), (x + s, TM))]
    fine = [seg(TW, TH, a, b, 0.95) for a, b in edges]
    bold = [seg(TW, TH, a, b, 1.9) for a, b in edges]
    out = np.zeros((512, TH, TW, 4), np.uint8)
    out[..., :3] = INK
    for v in range(512):
        use = bold if v & 256 else fine
        a = np.zeros((TH, TW), np.float32)
        for k in range(8):
            if v >> k & 1:
                a = np.maximum(a, use[k])
        out[v, ..., 3] = a * (255 if v & 256 else 232)
    return Image.fromarray(out.reshape(512 * TH, TW, 4), "RGBA")


SPOTW = 90


def spots():
    S, c, out = 4, SPOTW * 2, []

    def ring(d, r, w, a=255): d.ellipse([c - r * S, c - r * S, c + r * S, c + r * S], outline=INK + (a,), width=max(1, int(w * S)))

    def flower(d, r, w):
        for k in range(6):
            t = math.radians(60 * k - 90)
            x, y, q = c + math.cos(t) * r * 0.62 * S, c + math.sin(t) * r * 0.62 * S, r * 0.42 * S
            d.ellipse([x - q, y - q, x + q, y + q], outline=INK, width=int(w * S))
        q = r * 0.24 * S
        d.ellipse([c - q, c - q, c + q, c + q], fill=INK)
    for k in range(12):
        im = Image.new("RGBA", (SPOTW * S, SPOTW * S), INK + (0,))
        d = ImageDraw.Draw(im)
        if k in (1, 2):
            r = (4.0, 5.5)[k - 1]
            d.ellipse([c - r * S, c - r * S, c + r * S, c + r * S], fill=INK)
            ring(d, (10, 14)[k - 1], 1.6)
        elif k == 3:
            flower(d, 12, 1.4)
        elif k >= 10:
            flower(d, (17, 14.5)[k - 10], 2.0)
            ring(d, (24, 30)[k - 10], 1.3, (190, 90)[k - 10])
        elif k >= 4:
            u = (k - 4) / 5
            flower(d, 9 + 5 * u, 1.6)
            ring(d, 15 + 27 * u, 2.4 - 1.4 * u, int(255 - 190 * u))
            ring(d, 9 + 21 * u, 1.4 - 0.5 * u, int(200 - 170 * u))
        out.append(im.resize((SPOTW, SPOTW), Image.LANCZOS))
    return strip(out)


def turning(stem, n, size):
    """The rendered knob, frame by frame, its box cut to a soft circle so nothing of the plate shows twice."""
    y, x = np.mgrid[:size, :size] + 0.5
    a = (np.clip((size / 2 - 1 - np.hypot(x - size / 2, y - size / 2)) / 4, 0, 1) * 255).astype(np.uint8)
    fr = []
    for i in range(n):
        im = Image.open(os.path.join(CH, "frames", "%s_%02d.png" % (stem, i))).convert("RGBA")
        assert im.size == (size, size), im.size
        im.putalpha(Image.fromarray(a))
        fr.append(im)
    return strip(fr)


def led(col, n, lit):
    def one(on):
        S, w = 6, 40
        y, x = np.mgrid[:w * S, :w * S] / S - w / 2
        r = np.hypot(x, y)
        out = np.zeros((w * S, w * S, 4), np.float32)
        base = np.array(col if on else [v * 0.30 for v in col], np.float32)
        out[..., :3] = base * (1 + (0.9 if on else 0.5) * np.exp(-((x + 2) ** 2 + (y + 2.5) ** 2) / 6))[..., None]
        out[..., 3] = np.clip((8 - r) * 2, 0, 1) * 255
        rim = (r > 7) & (r < 9.4)
        out[rim] = (96, 90, 80, 255)
        if on:
            halo = np.exp(-(np.maximum(r - 8, 0) / 5) ** 2) * 105 * (r > 9)
            out[..., :3] = np.where((r > 9.4)[..., None], np.array(col, np.float32), out[..., :3])
            out[..., 3] = np.maximum(out[..., 3], halo)
        return Image.fromarray(np.clip(out, 0, 255).astype(np.uint8), "RGBA").resize((w, w), Image.LANCZOS)
    a, b = one(False), one(True)
    return strip([b if i in lit else a for i in range(n)])


def plate_key(w, h, s, pitch, dark):
    """A flat key printed on the glass: ink outline, or ink all over."""
    im = Image.new("RGBA", (w, h))
    d = ImageDraw.Draw(im)
    d.rounded_rectangle([1, 1, w - 2, h - 2], 7, fill=INK if dark else PAPER + (110,), outline=INK, width=2)
    text(im, w // 2, (h - 7 * pitch + 1) // 2, s, pitch, PAPER if dark else INK, mid=True)
    return im


def finish(name, bg, cols, boxes):
    file = "bg_%s.png" % name.lower()
    save(file, bg)
    tabs.append((obj(("version", 1), ("tabName", name), ("fnKeyIndex", len(tabs)), ("fnKeySubIndex", 0),
                     ("componentDefinition", component_definition([], list(kids), "ff3a2418", bg_image=file)),
                     ("qlinkBoundsData", [rect(*b) for b in boxes])), cols, file, list(shown), boxes))
    print("  %-7s %4d widgets" % (name, len(kids)))
    kids.clear(); shown.clear()


# ==== PLAY ======================================================================================================================
def play():
    bg = page("plate_play.png", G.LCD_PLAY)
    d = ImageDraw.Draw(bg, "RGBA")
    x0, y0, s = G.X0, G.Y0, G.STEP
    x1 = x0 + 63 * s
    for c in range(65):                                   # the ruler the sweep runs along: 16 beats, four chords
        x = x0 + c * s - s / 2
        big = c % 16 == 0
        if c % 4 == 0:
            d.line([x, 114 - (9 if big else 4), x, 114], fill=INK if big else INK + (150,), width=2)
    top = 71
    lamp("score name", save("scorename.png", lambda: words(("BEST", "SCORE", "BEST", "SCORE"), 90, 3)), 4, "State", 168, top + 4, 90, 21)
    for i in range(4):
        lamp("score %d" % i, digits(4), 11, SCORE + i, 272 + 24 * i, top, 20, 28)
    lamp("combo", save("combo.png", lambda: words([""] + ["x%d" % i for i in range(1, 9)], 48, 4)), 9, "Combo", 398, top, 48, 28)
    roots = ["C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"]
    quals = ["maj7", "maj9", "m7", "m9", "7", "9"]
    lamp("chord", save("chord.png", lambda: words([r + q for r in roots for q in quals] + [""], 150, 4, mid=True)), 73, "Chord", 565, top, 150, 28)

    def beats():
        out = []
        for k in range(5):
            f = Image.new("RGBA", (4 * 112, 22 * 4))
            e = ImageDraw.Draw(f)
            for j in range(4):
                cx, on = (14 + 28 * j) * 4, k == j + 1
                r = (8 if on else 5) * 4
                e.ellipse([cx - r, 44 - r, cx + r, 44 + r], fill=INK if on else None, outline=INK, width=6)
            out.append(f.resize((112, 22), Image.LANCZOS))
        return strip(out)
    lamp("beat", save("beat.png", beats), 5, "Beat", 820, top + 3, 112, 22)
    lamp("bars name", save("barsname.png", lambda: words(("", "BARS", "", ""), 90, 3, right=True)), 4, "State", 970, top + 4, 90, 21)
    for i in range(2):
        lamp("bars %d" % i, digits(4), 11, BARS + i, 1070 + 24 * i, top, 20, 28)

    # where the sweep is: a little arrow on the ruler
    def arrow():
        im = Image.new("RGBA", (16 * 4, 14 * 4))
        ImageDraw.Draw(im).polygon([(4, 4), (60, 4), (32, 52)], fill=INK)
        return im.resize((16, 14), Image.LANCZOS)
    save("arrow.png", arrow)
    i = NAME["Sweep At"]
    q = (x0 - 16, 102, 976, 14)

    def sweep():
        im = Image.new("RGBA", (q[2], q[3]))
        im.alpha_composite(ASSETS["arrow.png"], (int(960 * value(i)), 0))
        return im
    # shown only: a component of its own that lets every touch through
    defs["sweep mark"] = component_definition([], [entry("mark", "Slider", obj(
        ("version", 3), ("sliderType", "TrackAndThumb"), ("direction", "Horizontal"), ("thumbImage", "arrow.png"), ("thumbTrackVisible", False),
        ("revealedImage", ""), ("handleName", H(i))), rect(0, 0, q[2], q[3]), "No", "Show", "Always")], "00000000", ignore_mouse=True)
    put("sweep", "sweep mark", obj(("version", 1), ("handleName", "Data")), q, when=cond(1, 2, RUN), pic=sweep, remap=[("Data", H(i))])

    save("line.png", tiles)
    for ty in range(24):
        for tx in range(32):
            t = ty * 32 + tx
            lamp("line %d" % t, "line.png", 512, TILE + t, int(x0 - TM + 30 * tx), int(y0 - TM + s * ty), TW, TH)
    save("spot.png", spots)
    for k in range(65):
        cx, cy = x0 + s * (2 + 5 * (k % 13)), y0 + s * (2 + 5 * (k // 13))
        lamp("dot %d" % k, "spot.png", 12, SPOT + k, cx - SPOTW // 2, cy - SPOTW // 2, SPOTW, SPOTW)

    def hint():
        f = [Image.new("RGBA", (780, 21)) for _ in range(4)]
        text(f[0], 390, 0, "TURN THE BIG KNOBS TO DRAW, OR TAP GAME", 3, mid=True)
        return strip(f)
    lamp("hint", save("hint.png", hint), 4, "State", 640 - 390, 442, 780, 21)

    def pen():
        im = Image.new("RGBA", (22 * 4, 22 * 4))
        ImageDraw.Draw(im).ellipse([12, 12, 75, 75], outline=INK, width=7)
        return im.resize((22, 22), Image.LANCZOS)
    save("pen.png", pen)
    dx, dy = NAME["Draw X"], NAME["Draw Y"]
    box = (x0, y0, 63 * s, 23 * s)

    def ring():
        im = Image.new("RGBA", (box[2] + 22, box[3] + 22))
        im.alpha_composite(ASSETS["pen.png"], (int(value(dx) * box[2]), int((1 - value(dy)) * box[3])))
        return im
    put("pen", "XYPad", obj(("version", 1), ("xPositionHandle", H(dx)), ("yPositionHandle", H(dy)), ("image", "pen.png")), box, invalid="Show")
    shown.append((ring, (x0 - 11, y0 - 11, 0, 0), None))
    touch.append((len(tabs), "pen", box, None))

    for p, stem, n, size, c, drag in (("Draw X", "dialx", G.DIAL_FRAMES, G.DIAL_BOX, G.DIAL_X, "Horizontal"), ("Draw Y", "dialy", G.DIAL_FRAMES, G.DIAL_BOX, G.DIAL_Y, "Vertical"),
                                      ("Echo", "minil", G.MINI_FRAMES, G.MINI_BOX, G.MINI_L, "Vertical"), ("Rhythm", "minir", G.MINI_FRAMES, G.MINI_BOX, G.MINI_R, "Vertical")):
        x, y, _, _ = G.crop(c, size)
        knob(p, save(stem + ".png", lambda: turning(stem, n, size)), n, x, y, size, size, drag, ring=AMBER)
    lamps = dict(game=((255, 58, 40), 4, "State"), play=((92, 220, 96), 2, "Running"), stop=(AMBER, 2, "Stopped"))
    for nm, p in (("game", "Start Game"), ("play", "Play Stop"), ("stop", "Stop"), ("shake", "Shake")):
        a = G.KEYS[nm]
        if nm in lamps:
            col, n, par = lamps[nm]
            lamp(nm + " lamp", save(nm + "_led.png", led(col, n, (1,))), n, par, a[0] + 6, (a[1] + a[3]) // 2 - 20, 40, 40)
        key(nm, p, (a[0], a[1], a[2] - a[0], a[3] - a[1]))

    # the end of a game: a card on the glass
    over = cond(3, 4, STATE)
    W, HH = 600, 268
    X, Y = 640 - W // 2, 162

    def card():
        im = Image.new("RGBA", (W, HH))
        e = ImageDraw.Draw(im)
        e.rounded_rectangle([0, 0, W - 1, HH - 1], 14, fill=(136, 150, 130, 255), outline=INK, width=3)
        e.rounded_rectangle([8, 8, W - 9, HH - 9], 9, outline=INK + (120,), width=1)
        text(im, 36, 34, "YOUR TUNE", 4); text(im, 36, 116, "BEST COMBO", 3)
        return im
    still("card", save("card.png", card), X, Y, W, HH, over)
    for i in range(4):
        lamp("card score %d" % i, digits(8), 11, SCORE + i, X + 366 + 48 * i, Y + 32, 40, 56, over)
    lamp("card combo", save("combo3.png", lambda: words([""] + ["x%d" % i for i in range(1, 9)], 48, 3)), 9, "Combo", X + 228, Y + 116, 48, 21, over)
    lamp("card best", save("newbest.png", lambda: strip([Image.new("RGBA", (190, 40)), plate_key(190, 40, "NEW BEST!", 3, True)])), 2, "New Best", X + 366, Y + 106, 190, 40, over)
    for nm, p, x in (("PLAY AGAIN", "Start Game", 36), ("KEEP PLAYING", "Keep Playing", 308)):
        f = save(p.split()[0].lower() + "_key.png", plate_key(256, 76, nm, 3, p == "Start Game"))
        key(nm, p, (X + x, Y + 166, 256, 76), f, f, when=over)
    finish("PLAY", bg, [["Draw X", "Draw Y", "Echo", "Rhythm"]], [])


# ==== TUNE ======================================================================================================================
COLS = [["Key", "Scale", "Chords", "Voice"], ["Groove", "Snap", "Swing", "Sweep"], ["Lead", "Pad", "Bass", "Rhythm"], ["Echo", "Space", "Lines Last", "Volume"]]


def bar():
    out = []
    for k in range(41):
        f = Image.new("RGBA", (CW, CHH))
        d = ImageDraw.Draw(f)
        for j in range(40):
            d.rectangle([TX + j * 4, 46, TX + j * 4 + 2, 74], fill=INK + (255 if j < k else 46,))
        out.append(f)
    return strip(out)


def cell(bg, p, x, y, name=None):
    d = ImageDraw.Draw(bg, "RGBA")
    d.rounded_rectangle([x, y, x + CW - 1, y + CHH - 1], 7, fill=(178, 194, 168, 84), outline=INK + (150,), width=1)
    text(bg, x + TX, y + 12, name or p.upper(), 3)
    q = P[NAME[p]]
    if q["choices"]:
        n = len(q["choices"])
        f = save("words_%s.png" % p.lower().replace(" ", ""), lambda: strip(
            [(lambda im: (text(im, TX, 46, c, 4), im)[1])(Image.new("RGBA", (CW, CHH))) for c in q["choices"]]))
        knob(p, f, n, x, y, CW, CHH, "Horizontal")
    else:
        knob(p, save("bar.png", bar), 41, x, y, CW, CHH, "Horizontal", (CW - 90, 40, 78, 40))


def big():
    bg = page("plate_big.png", G.LCD_BIG)
    return bg


def tune():
    bg = big()
    for c, col in enumerate(COLS):
        for r, p in enumerate(col):
            cell(bg, p, CX0 + c * (CW + GX), CY0 + r * (CHH + GY))
    text(bg, CX0 + TX, 482, "TAP A KEY", 3)
    text(bg, CX0 + 1128 - TX, 482, "THE CHORDS FOLLOW", 3, right=True)
    ks = P[NAME["Key"]]["choices"]
    for i, k in enumerate(ks):
        black = len(k) > 1

        def art(on):
            w, h = 88, 72
            im = Image.new("RGBA", (w, h))
            e = ImageDraw.Draw(im)
            if on:
                e.rounded_rectangle([0, 0, w - 1, h - 1], 8, fill=INK)
                text(im, w // 2 + 1, 22, k, 4, (222, 234, 212), mid=True)
            else:
                e.rounded_rectangle([1, 1, w - 2, h - 2], 8, fill=(78, 90, 76, 255) if black else (160, 174, 152, 255), outline=INK, width=2)
                text(im, w // 2 + 1, 22, k, 4, (222, 234, 212) if black else INK, mid=True)
            return im
        a, b = save("key%d_on.png" % i, art(True)), save("key%d_off.png" % i, art(False))
        key("Key %s" % k, "Key", (CX0 + 3 + 94 * i, 512, 88, 72), a, b, i, 12)
    finish("TUNE", bg, COLS, [(CX0 + c * (CW + GX) - 4, CY0 - 4, CW + 8, 4 * CHH + 3 * GY + 8) for c in range(4)])


# ==== SCORES ====================================================================================================================
def scores():
    bg = big()
    d = ImageDraw.Draw(bg, "RGBA")
    text(bg, 100, 88, "HIGH SCORES", 5)
    for r in range(5):
        y = 156 + 84 * r
        text(bg, 100, y, str(r + 1), 5)
        for j in range(19):
            d.rectangle([152 + 14 * j, y + 28, 155 + 14 * j, y + 31], fill=INK + (130,))
        for i in range(4):
            lamp("best %d %d" % (r, i), digits(5), 11, HID + 4 * r + i, 432 + 30 * i, y, 25, 35)
    d.line([604, 88, 604, 570], fill=INK + (120,), width=2)
    text(bg, 640, 88, "HOW TO PLAY", 5)
    for i, t in enumerate(("Tap GAME. Dots appear on the", "screen. Run your line through", "them before the bars are up.", "", "Catch them on the beat and in",
                           "a row: the combo climbs to x8", "and the band joins in.", "", "Every dot you catch blooms and", "stays in the tune as a bell.")):
        text(bg, 640, 142 + 30 * i - 14 * (i > 3) - 14 * (i > 7), t, 3)
    cell(bg, "Game Length", 640, 440)
    f = save("wipe_key.png", plate_key(256, 92, "CLEAR SCORES", 3, False))
    key("Clear Scores", "Clear Scores", (930, 440, 256, 92), f, f)
    text(bg, 640, 550, "SAVED WITH YOUR PROJECT", 3)
    finish("SCORES", bg, [["Game Length"]], [(636, 436, CW + 8, CHH + 8)])


def tidy():
    """No two touch areas of a page may cover each other (the end card covers the pen on purpose)."""
    for i, (t, n, a, w) in enumerate(touch):
        if a[2] < 48 or a[3] < 48:
            sys.exit("make_skin: %s is smaller than a finger" % n)
        for t2, n2, b, w2 in touch[i + 1:]:
            if t == t2 and "pen" not in (n, n2) and a[0] < b[0] + b[2] and b[0] < a[0] + a[2] and a[1] < b[1] + b[3] and b[1] < a[1] + a[3]:
                sys.exit("make_skin: %s and %s overlap" % (n, n2))


def preview(tab, demo):
    DEMO.clear(); DEMO.update(demo)
    _, _, file, items, boxes = tab
    im = ASSETS[file].convert("RGBA")
    for pic, q, when in items:
        if when:
            _, i, n, h = when[0].split("/")
            if round(value(int(h.split()[1])) * (int(n) - 1)) != int(i):
                continue
        p = pic()
        im.alpha_composite(p, (int(q[0]), int(q[1])))
    return im


def qmap(cols):
    m = {13 + c - 4 * r: NAME[p] for c, col in enumerate(cols) for r, p in enumerate(col)}
    return Obj(("Q-Link %d" % q, m.get(q, -1)) for q in range(1, 17))


def write(file, data):
    with open(os.path.join(A.out, file), "w", encoding="utf-8", newline="\n") as f:
        f.write(dump_json(data) + "\n")


def main():
    play(); tune(); scores(); tidy()
    if os.path.isdir(A.out):
        shutil.rmtree(A.out)
    os.makedirs(A.out)
    raw = 0
    for n, im in ASSETS.items():
        im.save(os.path.join(A.out, n), optimize=True)
        raw += im.width * im.height * 4
    print("  %d pictures, %.1f MB unpacked" % (len(ASSETS), raw / 1e6))
    defs["knob overlay"] = overlay_component("KnobOverlay", knob_overlay_data(False), "ff3a2418")
    rep = [obj(("key", H(p["index"])), ("value", [str(c) for c in p["choices"]])) for p in P if p["choices"] and p["index"] < STATE]
    write("TUI.json", obj(("pageData", obj(("version", 1),
        ("componentDefinitions", obj(("version", 2), ("importFiles", []), ("localComponentDefinitions", [obj(("key", k), ("value", v)) for k, v in defs.items()]))),
        ("replacementStrings", rep), ("info", obj(("version", 1), ("type", "CompleteDescription"))), ("tabs", [t[0] for t in tabs])))))
    write("Q-Links.json", obj(("version", 4), ("info", obj(("version", 1), ("type", "CompleteDescription"))),
        ("Screen Mode Q-Links", obj(("version", 4), ("map", [obj(("Tab", i + 1), ("SubTab", 1), ("Bank Direction", "Column"), ("Q-Links", qmap(t[1]))) for i, t in enumerate(tabs)]))),
        ("Program Mode Q-Links", qmap([["Draw X", "Draw Y", "Echo", "Rhythm"], ["Key", "Scale", "Chords", "Voice"], ["Groove", "Sweep", "Pad", "Bass"], ["Swing", "Space", "Lines Last", "Volume"]]))))
    if A.preview:
        shutil.rmtree(A.preview, ignore_errors=True)
        os.makedirs(A.preview)
        n = NAME

        def dig(at, s): return {at + i: (10 if c == " " else int(c)) / 10 for i, c in enumerate(s)}
        game = {STATE: 1 / 3, RUN: 1, n["Sweep At"]: 61 / 128, n["Beat"]: 4 / 4, n["Combo"]: 5 / 8, n["Chord"]: 31 / 72, n["Draw X"]: 0.60, n["Draw Y"]: 0.40,
                **dig(SCORE, " 340"), **dig(BARS, "17")}
        for k, f in ((4, 3), (15, 3), (18, 11), (31, 3), (34, 6), (36, 2), (24, 1), (49, 1), (10, 1), (55, 3)):
            game[SPOT + k] = f / 11
        for t in range(768):                                 # the title's line, one part of it ringing
            v = round(norm(TILE + t) * 511)
            if v and (t % 32) in (14, 15):
                game[TILE + t] = (v | 256) / 511
        shots = [("1_title", 0, {}), ("2_game", 0, game), ("3_game_over", 0, {**game, STATE: 1, n["New Best"]: 1}),
                 ("6_stopped", 0, {**game, RUN: 0, n["Beat"]: 0, n["Stopped"]: 1}), ("4_tune", 1, {}), ("5_scores", 2, {**dig(HID, "1280 940 610 455  85")})]
        for f, t, demo in shots:
            preview(tabs[t], demo).convert("RGB").save(os.path.join(A.preview, f + ".png"))


main()
