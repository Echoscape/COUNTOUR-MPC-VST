#!/usr/bin/env python3
"""build_skins.py - Contour (MPC) touch UI -> ../skins/

  F1 EDIT   hand-made curve editor:
            * module rail (12 modules): tap a name to edit it, ON switch, live activity bar
            * LOW / MID / HIGH band and section buttons (Cutoff / Resonance, Send / Return ...)
            * the curve: 32-column picture of the selected curve with a playhead; tap the 16 x 9 grid to
              draw nodes (Node Shape STEP / LINE / SMOOTH), or pick a WAVE
            * LENGTH, SPEED, SMOOTH, BAND MIX, LOW / HIGH SPLIT, trigger mode
            * envelope follower (ON, PUSH / FOLLOW, amount, threshold, attack, release), meters, SAVE
  F2 MODS A / MODS B   F3 SHAPE / NODES / ENV   F4 FILTER / DRIVE / CRUSH / LIQUID / MORE   F5 NOISE / REVERB   F6 PRESET

Original ECHOSCAPE artwork ("topographic contour" theme), drawn here from code.
Usage (after a native build so build/params.json exists):
    python3 skin/build_skins.py --sdk /path/to/mpc-plugin-builder-sdk [--preview edit.png]
"""
import argparse
import math
import os
import random
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
PROJECT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import neonkit as nk  # noqa: E402

W, H = nk.W, nk.H
FONTS = "/usr/share/fonts/truetype/google-fonts/ofl"
NAVY = (9, 13, 28)
TEAL = (64, 224, 208)
AMBER = (255, 184, 64)
CORAL = (255, 96, 110)
VIOLET = (150, 120, 255)
SNOW = (232, 240, 255)
DIM = (120, 140, 175)

MODS = ["Volume", "Time", "Filter", "Pan", "Width", "Drive", "Crush", "Liquid", "Noise", "Reverb", "Pitch", "Dynamics"]
MOD_COL = [TEAL, AMBER, CORAL, (110, 200, 255), (180, 140, 255), (255, 120, 60), (200, 230, 90), (90, 170, 255),
           (220, 220, 220), (160, 120, 255), (255, 140, 200), (120, 255, 170)]

PAGES = [
    ("MODS A", [x for m in MODS[:6] for x in (m + " On", m + " Mix")]),
    ("MODS B", [x for m in MODS[6:] for x in (m + " On", m + " Mix")]),
    ("SHAPE", ["Edit Module", "Edit Band", "Edit Section", "Length", "Speed", "Sync", "Trigger", "Trig Source", "Smooth", "Band Mix",
               "Node Shape", "Wave", "Low Split", "High Split", "Master Mix", "Output"]),
    ("NODES", ["Node %d" % i for i in range(1, 17)]),
    ("ENV", ["Env On", "Env Mode", "Env Amount", "Env Threshold", "Env Attack", "Env Release"]),
    ("FILTER", ["Filter Type", "Filter Drive", "Filter Stereo"]),
    ("DRIVE", ["Drive Style", "Drive In", "Drive Out", "Drive Tone"]),
    ("CRUSH", ["Crush Treble", "Crush Jitter"]),
    ("LIQUID", ["Liquid Type", "Liquid Mode", "Liquid Stages", "Liquid Stereo"]),
    ("MORE", ["Pan Mode", "Haas Mix", "Haas Time", "Volume Gain", "Width Gain", "Time Range", "Pitch Grain"]),
    ("NOISE", ["Noise Type", "Noise Level", "Noise HP", "Noise LP", "Noise Mono"]),
    ("REVERB", ["Reverb Type", "Reverb Decay", "Reverb Pre", "Reverb Size", "Reverb Width", "Reverb Gate"]),
    ("PRESET", ["Bank", "Preset", "Save Preset", "Master Mix", "Output"]),
]
FN = {"MODS A": (1, 0), "MODS B": (1, 1), "SHAPE": (2, 0), "NODES": (2, 1), "ENV": (2, 2),
      "FILTER": (3, 0), "DRIVE": (3, 1), "CRUSH": (3, 2), "LIQUID": (3, 3), "MORE": (3, 4),
      "NOISE": (4, 0), "REVERB": (4, 1), "PRESET": (5, 0)}
DYNAMIC = {"Preset", "Bank", "Edit Section", "Length", "Low Split", "High Split", "Speed"} | {"Node %d" % i for i in range(1, 17)}
BIPOLAR = ("Env Amount", "Filter Stereo", "Drive Tone", "Liquid Stereo", "Drive In", "Drive Out", "Volume Gain", "Width Gain")
QLINKS = ["Preset", "Bank", "Edit Module", "Edit Band", "Edit Section", "Length", "Speed", "Smooth",
          "Band Mix", "Wave", "Low Split", "High Split", "Env Amount", "Node Shape", "Master Mix", "Output"]
THEME = {"kit": "mpc-red", "accent": "ff40e0d0", "background": "ff090d1c", "text": "ffe8f0ff", "muted": "ff7890b0"}

# layout
RAIL_X, RAIL_Y, ROW = 12, 70, 45
ED_X, ED_Y, COLW, ED_H = 256, 128, 23, 288          # 32 columns x 23 px
NODE_W, ROWS = 46, 9
CELL_H = ED_H / ROWS
RX = 1012


def font(name, size):
    from PIL import ImageFont
    files = {"anton": "anton/Anton-Regular.ttf", "black": "archivoblack/ArchivoBlack-Regular.ttf", "mono": "anonymouspro/AnonymousPro-Bold.ttf"}
    p = os.path.join(FONTS, files[name])
    if os.path.exists(p):
        return ImageFont.truetype(p, size)
    return nk.font(size, "display")


# ---------------------------------------------------------------- art
def topo_background(seed=3):
    """Original topographic contour field: iso-lines of a smooth height map."""
    import numpy as np
    from PIL import Image, ImageFilter
    rnd = np.random.RandomState(seed)
    yy, xx = np.mgrid[0:H, 0:W].astype(np.float32)
    f = np.zeros((H, W), np.float32)
    for _ in range(9):
        cx, cy, s, a = rnd.uniform(0, W), rnd.uniform(0, H), rnd.uniform(120, 420), rnd.uniform(-1, 1)
        f += a * np.exp(-((xx - cx) ** 2 + (yy - cy) ** 2) / (2 * s * s))
    f += 0.15 * np.sin(xx / 97.0) * np.cos(yy / 71.0)
    lv = f * 14.0
    frac = np.abs(lv - np.round(lv))
    lines = np.clip(1.0 - frac / 0.06, 0, 1)
    major = (np.round(lv).astype(int) % 5 == 0).astype(np.float32)
    base = np.zeros((H, W, 4), np.float32)
    grad = (yy / H)[..., None]
    base[..., :3] = np.array(NAVY, np.float32) * (1.0 - 0.3 * grad) + np.array((20, 14, 40), np.float32) * 0.3 * grad
    base[..., 3] = 255
    col = np.array(TEAL, np.float32) * (1 - major[..., None]) + np.array(AMBER, np.float32) * major[..., None]
    a = (lines * (0.16 + 0.22 * major))[..., None]
    base[..., :3] = base[..., :3] * (1 - a) + col * a
    im = Image.fromarray(base.astype(np.uint8), "RGBA")
    glow = Image.fromarray((np.dstack([col * (lines * major)[..., None] * 0.6, lines * major * 255])).astype(np.uint8), "RGBA")
    im.alpha_composite(glow.filter(ImageFilter.GaussianBlur(4)))
    nk.vignette(im, 140)
    return im


def panel(im, box, edge=TEAL, fill=(10, 16, 34, 215), r=12, w=2):
    from PIL import Image, ImageDraw
    lay = Image.new("RGBA", im.size, (0, 0, 0, 0))
    d = ImageDraw.Draw(lay)
    d.rounded_rectangle(box, r, fill=fill, outline=edge + (190,), width=w)
    im.alpha_composite(lay)


def label(im, xy, s, size=13, col=DIM, kind="black", anchor="la"):
    from PIL import ImageDraw
    ImageDraw.Draw(im).text(xy, s, font=font(kind, size), fill=col + (255,), anchor=anchor)


def pillimg(out, name, w, h, col, text, on, size=14, solid=False):
    from PIL import Image, ImageDraw
    im = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    if on:
        d.rounded_rectangle((2, 2, w - 3, h - 3), 9, fill=col + (255,))
        d.text((w / 2, h / 2), text, font=font("black", size), fill=NAVY + (255,), anchor="mm")
        im = nk.glow(im, 4, 0.7)
    else:
        d.rounded_rectangle((2, 2, w - 3, h - 3), 9, fill=(14, 22, 44, 235) if solid else (0, 0, 0, 0), outline=col + (150,), width=2)
        d.text((w / 2, h / 2), text, font=font("black", size), fill=col + (210,), anchor="mm")
    nk.save(im, out, name)


def editor_frame(im):
    from PIL import ImageDraw
    panel(im, (ED_X - 10, ED_Y - 10, ED_X + 32 * COLW + 10, ED_Y + ED_H + 10), TEAL, (6, 10, 24, 235))
    d = nk.Blend(im)
    for r in range(ROWS):
        y = ED_Y + r * CELL_H + CELL_H / 2
        d.line((ED_X, y, ED_X + 32 * COLW, y), fill=(60, 90, 130, 70 if r != 4 else 140), width=1)
    for c in range(17):
        x = ED_X + c * NODE_W
        d.line((x, ED_Y, x, ED_Y + ED_H), fill=(60, 90, 130, 140 if c % 4 == 0 else 60), width=2 if c % 4 == 0 else 1)
    for k, t in enumerate(["1", "2", "3", "4"]):
        label(im, (ED_X + k * NODE_W * 4 + 4, ED_Y + ED_H + 12), "BEAT " + t if False else t, 11, DIM)


def make_images(out):
    from PIL import Image, ImageDraw
    bg = topo_background()
    nk.logo(bg, (18, -6), "CONTOUR", 46, (TEAL, AMBER))
    label(bg, (200, 34), "BY ECHOSCAPE", 11, DIM)
    panel(bg, (300, 8, 1100, 56), AMBER, (10, 16, 34, 200))
    label(bg, (312, 14), "BANK", 10, AMBER)
    label(bg, (560, 14), "PRESET", 10, AMBER)
    label(bg, (1112, 6), "MIX", 10, DIM)
    label(bg, (1196, 6), "OUT", 10, DIM)
    # module rail
    panel(bg, (RAIL_X - 4, RAIL_Y - 8, 238, RAIL_Y + 12 * ROW + 2), TEAL)
    # editor header
    label(bg, (ED_X - 6, 74), "BAND", 10, DIM)
    label(bg, (622, 58), "SECTION", 10, DIM)
    editor_frame(bg)
    # lower controls
    panel(bg, (ED_X - 10, 436, ED_X + 32 * COLW + 10, 616), VIOLET)
    for x, t in [(272, "LENGTH"), (366, "SPEED"), (460, "SMOOTH"), (554, "BAND MIX"), (648, "LOW SPLIT"), (742, "HIGH SPLIT"), (848, "WAVE")]:
        label(bg, (x + 38, 444), t, 10, DIM, anchor="ma")
    label(bg, (ED_X, 548), "NODES", 10, DIM)
    label(bg, (560, 548), "TRIGGER", 10, DIM)
    # right column
    panel(bg, (RX - 4, 66, W - 10, 380), CORAL)
    label(bg, (RX + 8, 74), "ENVELOPE FOLLOWER", 11, CORAL)
    for x, y, t in [(RX + 10, 190, "AMOUNT"), (RX + 135, 190, "THRESH"), (RX + 10, 290, "ATTACK"), (RX + 135, 290, "RELEASE")]:
        label(bg, (x + 50, y), t, 10, DIM, anchor="ma")
    panel(bg, (RX - 4, 388, W - 10, 616), TEAL)
    label(bg, (RX + 8, 396), "IN", 10, DIM)
    label(bg, (RX + 44, 396), "OUT", 10, DIM)
    pages = topo_background(5)
    pages.alpha_composite(Image.new("RGBA", (W, H), NAVY + (120,)))
    nk.logo(pages, (1040, -4), "CONTOUR", 30, (TEAL, AMBER))
    nk.save(pages, out, "bg_pages.png")

    # rail buttons, on switches, activity bars
    for k, m in enumerate(MODS):
        pillimg(out, "mod%d_on.png" % k, 150, ROW - 6, MOD_COL[k], m.upper(), True, 15)
        pillimg(out, "mod%d_off.png" % k, 150, ROW - 6, MOD_COL[k], m.upper(), False, 15, solid=True)
        pillimg(out, "on%d_on.png" % k, 52, ROW - 6, MOD_COL[k], "ON", True, 13)
        pillimg(out, "on%d_off.png" % k, 52, ROW - 6, MOD_COL[k], "OFF", False, 12)
        for f in range(1, 9):
            im = Image.new("RGBA", (8, ROW - 6), (0, 0, 0, 0))
            d = ImageDraw.Draw(im)
            hh = int((ROW - 8) * f / 8)
            d.rectangle((1, ROW - 7 - hh, 6, ROW - 7), fill=MOD_COL[k] + (255,))
            nk.save(nk.glow(im, 2, 0.8), out, "act%d_%02d.png" % (k, f))
    for k, t in enumerate(["LOW", "MID", "HIGH"]):
        pillimg(out, "band%d_on.png" % k, 92, 40, AMBER, t, True)
        pillimg(out, "band%d_off.png" % k, 92, 40, AMBER, t, False, solid=True)
    for k in range(4):
        pillimg(out, "sec%d_on.png" % k, 50, 40, TEAL, str(k + 1), True, 16)
        pillimg(out, "sec%d_off.png" % k, 50, 40, TEAL, str(k + 1), False, 16, solid=True)
    for k, t in enumerate(["STEP", "LINE", "SMOOTH"]):
        pillimg(out, "shape%d_on.png" % k, 96, 40, VIOLET, t, True, 13)
        pillimg(out, "shape%d_off.png" % k, 96, 40, VIOLET, t, False, 13, solid=True)
    for k, t in enumerate(["LOOP", "RETRIG", "ONE-SHOT"]):
        pillimg(out, "trig%d_on.png" % k, 104, 40, CORAL, t, True, 13)
        pillimg(out, "trig%d_off.png" % k, 104, 40, CORAL, t, False, 13, solid=True)
    pillimg(out, "sync_on.png", 104, 40, AMBER, "FREE", True, 13)
    pillimg(out, "sync_off.png", 104, 40, AMBER, "TEMPO", False, 13, solid=True)
    pillimg(out, "env_on.png", 110, 42, CORAL, "ENV ON", True, 14)
    pillimg(out, "env_off.png", 110, 42, CORAL, "ENV OFF", False, 13, solid=True)
    for k, t in enumerate(["PUSH", "FOLLOW"]):
        pillimg(out, "emode%d_on.png" % k, 60, 42, CORAL, t, True, 11)
        pillimg(out, "emode%d_off.png" % k, 60, 42, CORAL, t, False, 11, solid=True)
    pillimg(out, "save_on.png", 150, 50, AMBER, "SAVING...", True, 15)
    pillimg(out, "save_off.png", 150, 50, AMBER, "SAVE PRESET", False, 14, solid=True)
    # curve columns: a filled bar with a bright crest, 17 heights
    for f in range(17):
        im = Image.new("RGBA", (COLW, ED_H), (0, 0, 0, 0))
        d = ImageDraw.Draw(im)
        y = int(ED_H - (ED_H - 6) * f / 16.0) - 3
        for yy in range(y, ED_H):
            t = (yy - y) / max(1, ED_H - y)
            a = int(150 * (1 - t) + 30)
            d.line((1, yy, COLW - 2, yy), fill=(TEAL[0], TEAL[1], TEAL[2], a))
        d.rectangle((0, y - 2, COLW - 1, y + 2), fill=SNOW + (255,))
        nk.save(nk.glow(im, 3, 0.9), out, "col%02d.png" % f)
    head = Image.new("RGBA", (COLW, ED_H), (0, 0, 0, 0))
    ImageDraw.Draw(head).rectangle((COLW // 2 - 2, 0, COLW // 2 + 1, ED_H), fill=AMBER + (220,))
    nk.save(nk.glow(head, 4, 1.2), out, "head.png")
    dot = Image.new("RGBA", (NODE_W, int(CELL_H)), (0, 0, 0, 0))
    ImageDraw.Draw(dot).ellipse((NODE_W / 2 - 8, CELL_H / 2 - 8, NODE_W / 2 + 8, CELL_H / 2 + 8), fill=AMBER + (255,), outline=NAVY + (255,), width=3)
    nk.save(nk.glow(dot, 4, 1.2), out, "node_on.png")
    nk.knob_strip(out, "knob.png", 64, 76, [TEAL, AMBER])
    nk.knob_strip(out, "knobb.png", 64, 76, [CORAL, AMBER], bipolar=True)
    nk.knob_strip(out, "knobs.png", 64, 52, [TEAL, AMBER])
    # bake every button's resting state into the background, so the layout reads even without off images
    def put(name, x, y):
        bg.alpha_composite(Image.open(os.path.join(out, name)).convert("RGBA"), (int(x), int(y)))
    for k in range(12):
        put("mod%d_off.png" % k, RAIL_X + 12, RAIL_Y + k * ROW)
    for k in range(3):
        put("band%d_off.png" % k, ED_X + 34 + k * 96, 70)
        put("shape%d_off.png" % k, ED_X + k * 100, 564)
        put("trig%d_off.png" % k, 560 + k * 108, 564)
    for k in range(4):
        put("sec%d_off.png" % k, 620 + k * 54, 70)
    for k in range(2):
        put("emode%d_off.png" % k, RX + 126 + k * 64, 96)
    nk.save(bg, out, "bg_edit.png")
    for f in range(1, 16):
        im = Image.new("RGBA", (26, 200), (0, 0, 0, 0))
        d = ImageDraw.Draw(im)
        h = int(200 * f / 15)
        for s in range(0, h, 8):
            c = TEAL if s < 130 else AMBER if s < 170 else CORAL
            d.rectangle((2, 200 - s - 6, 23, 200 - s - 1), fill=c + (255,))
        nk.save(im, out, "meter%02d.png" % f)


def perform(P):
    c = []
    c.append(nk.value("bank", P("Bank"), 312, 26, 240, 26, 16, AMBER, "left verticallyCentred"))
    c.append(nk.value("preset", P("Preset"), 560, 22, 530, 32, 20, SNOW, "left verticallyCentred"))
    c.append(nk.knob("mix", P("Master Mix"), "knobs.png", 64, 1108, 6, 52, 52))
    c.append(nk.knob("out", P("Output"), "knobs.png", 64, 1192, 6, 52, 52))
    for k in range(12):
        y = RAIL_Y + k * ROW
        c += nk.film_strip("act %d" % k, "act%d_" % k, P("Vis Mod %d" % (k + 1)), 9, RAIL_X, y, 8, ROW - 6, first=1)
        c.append(nk.button("mod %d" % k, "mod%d_on.png" % k, "mod%d_off.png" % k, P("Edit Module"), k, 12, RAIL_X + 12, y, 150, ROW - 6))
        c.append(nk.toggle("on %d" % k, P(MODS[k] + " On"), "on%d_on.png" % k, "on%d_off.png" % k, RAIL_X + 166, y, 52, ROW - 6))
    for k in range(3):
        c.append(nk.button("band %d" % k, "band%d_on.png" % k, "band%d_off.png" % k, P("Edit Band"), k, 3, ED_X + 34 + k * 96, 70, 92, 40))
    for k in range(4):
        c.append(nk.button("sec %d" % k, "sec%d_on.png" % k, "sec%d_off.png" % k, P("Edit Section"), k, 4, 620 + k * 54, 70, 50, 40))
    c.append(nk.value("secname", P("Edit Section"), 840, 70, 160, 40, 18, TEAL, "left verticallyCentred"))
    # the curve
    for col in range(32):
        c += nk.film_strip("col %d" % col, "col", P("Vis Col %d" % (col + 1)), 17, ED_X + col * COLW, ED_Y, COLW, ED_H)
    c += nk.marker_strip("head", "head.png", P("Vis Head"), 33, [(ED_X + i * COLW, ED_Y, COLW, ED_H) for i in range(32)])
    for n in range(16):
        for r in range(ROWS):
            level = 16 - 2 * r
            c.append(nk.button("n %d %d" % (n, r), "node_on.png", "blank.png", P("Node %d" % (n + 1)), level, 17,
                               ED_X + n * NODE_W, int(ED_Y + r * CELL_H), NODE_W, int(CELL_H)))
    # lower controls
    knobs = [("Length", 272, "knob.png"), ("Speed", 366, "knob.png"), ("Smooth", 460, "knob.png"), ("Band Mix", 554, "knob.png"),
             ("Low Split", 648, "knob.png"), ("High Split", 742, "knob.png"), ("Wave", 848, "knob.png")]
    for name, x, img in knobs:
        c.append(nk.knob("k " + name, P(name), img, 64, x, 458, 76, 76))
        c.append(nk.value("v " + name, P(name), x - 12, 520, 100, 22, 13, SNOW))
    for k in range(3):
        c.append(nk.button("shape %d" % k, "shape%d_on.png" % k, "shape%d_off.png" % k, P("Node Shape"), k, 3, ED_X + k * 100, 564, 96, 40))
    for k in range(3):
        c.append(nk.button("trig %d" % k, "trig%d_on.png" % k, "trig%d_off.png" % k, P("Trigger"), k, 3, 560 + k * 108, 564, 104, 40))
    c.append(nk.toggle("sync", P("Sync"), "sync_on.png", "sync_off.png", 890, 564, 104, 40))
    # envelope follower
    c.append(nk.toggle("env", P("Env On"), "env_on.png", "env_off.png", RX + 8, 96, 110, 42))
    for k in range(2):
        c.append(nk.button("em %d" % k, "emode%d_on.png" % k, "emode%d_off.png" % k, P("Env Mode"), k, 2, RX + 126 + k * 64, 96, 60, 42))
    for name, x, y, img in [("Env Amount", RX + 22, 148, "knobb.png"), ("Env Threshold", RX + 147, 148, "knob.png"),
                            ("Env Attack", RX + 22, 248, "knob.png"), ("Env Release", RX + 147, 248, "knob.png")]:
        c.append(nk.knob("k " + name, P(name), img, 64, x + 12, y + 56, 76 - 24, 76 - 24))
        c.append(nk.value("v " + name, P(name), x - 10, y + 108, 120, 20, 12, SNOW))
    c += nk.film_strip("in", "meter", P("Vis In"), 16, RX + 6, 416, 26, 120, first=1)
    c += nk.film_strip("outm", "meter", P("Vis Out"), 16, RX + 44, 416, 26, 120, first=1)
    c.append(nk.toggle("save", P("Save Preset"), "save_on.png", "save_off.png", RX + 90, 430, 150, 50))
    c.append(nk.text("hint", "TAP THE GRID TO DRAW", RX + 86, 500, 170, 20, 11, DIM))
    c.append(nk.text("hint2", "F2-F6: ALL SETTINGS", RX + 86, 524, 170, 20, 11, DIM))
    return c


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--sdk", required=True)
    ap.add_argument("--basic", action="store_true")
    ap.add_argument("--out", default=None)
    ap.add_argument("--preview", default=None)
    a = ap.parse_args()
    custom = [dict(name="EDIT", key=0, sub=0, build=perform, qlinks=QLINKS, bg="bg_edit.png")]
    dest = nk.build(PROJECT, a.sdk, PAGES, FN, custom, THEME, make_images, DYNAMIC, BIPOLAR, out=a.out, basic=a.basic)
    if a.preview and not a.basic:
        nk.preview(dest, "EDIT", a.preview)


if __name__ == "__main__":
    main()
