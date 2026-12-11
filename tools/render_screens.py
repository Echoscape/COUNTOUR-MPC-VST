#!/usr/bin/env python3
"""Render ECHOSCAPE store images from the plugin's real skin and real parameter values.

  1. Plugin Manager catalog screenshot (1280x628): the PERFORM page exactly as the MPC lays it out
     (TUI.json), every value label filled with the text the plugin reports.
  2. MPC Instruments-browser tile (270x110).

Parameter values come from the desktop build's test host:
  clap-host-test Constellation.clap --dump 2 > dump.txt

usage: render_screens.py --skins mpc/skins --dump dump.txt --fonts <dir with TitilliumWeb-*.ttf> --out docs/images
"""
import argparse
import math
import os
import random
import sys

from PIL import Image, ImageDraw, ImageFilter, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "mpc", "skin"))
import neonkit as nk  # noqa: E402  (reads TUI.json)

W, H = 1280, 628


def g(d, k, default=None):
    try:
        return nk.get(d, k)
    except KeyError:
        return default


def argb(s):
    s = s.lower()
    return tuple(int(s[i:i + 2], 16) for i in (2, 4, 6))


def load_dump(path):
    """vals: the host-side value (real value for stepped params, 0..1 otherwise); texts: display text;
    norms: 0..1 position (for knobs)."""
    vals, texts, norms = {}, {}, {}
    for line in open(path, encoding="utf-8"):
        p = line.rstrip("\n").split("\t")
        if len(p) >= 4 and p[0] == "P":
            i, v = int(p[1]), float(p[2])
            vals[i], texts[i] = v, p[3]
            lo, hi = (float(p[5]), float(p[6])) if len(p) >= 7 else (0.0, 1.0)
            norms[i] = (v - lo) / (hi - lo) if hi > lo else 0.0
    return vals, texts, norms


class Fonts:
    def __init__(self, d):
        self.d = d
        self.cache = {}

    def get(self, style, px_height):
        """A font whose ascent+descent is px_height (how JUCE / the MPC measure font height)."""
        name = {"SemiBold": "TitilliumWeb-SemiBold.ttf", "Bold": "TitilliumWeb-Bold.ttf",
                "Black": "TitilliumWeb-Black.ttf"}.get(style, "TitilliumWeb-SemiBold.ttf")
        key = (name, px_height)
        if key not in self.cache:
            path = os.path.join(self.d, name)
            probe = ImageFont.truetype(path, 100)
            a, dsc = probe.getmetrics()
            self.cache[key] = ImageFont.truetype(path, max(6, int(round(100.0 * px_height / (a + dsc)))))
        return self.cache[key]


def render_tab(skins, tab_name, vals, texts, norms, fonts):
    tui = nk.load_pairs(os.path.join(skins, "TUI.json"))
    tab = next(t for t in g(g(tui, "pageData"), "tabs") if g(t, "tabName") == tab_name)
    cd = g(tab, "componentDefinition")
    bg = g(g(g(cd, "backgroundData"), "focussed"), "image")
    im = Image.open(os.path.join(skins, bg)).convert("RGBA") if bg else Image.new("RGBA", (W, H), (6, 5, 12, 255))
    d = ImageDraw.Draw(im)

    def pidx(handle):
        return int(handle.split()[-1]) if handle and handle.startswith("Parameter") else None

    def img(name, size):
        return Image.open(os.path.join(skins, name)).convert("RGBA").resize(size, Image.LANCZOS)

    for c in g(cd, "componentsData"):
        cdata = g(c, "componentData")
        typ, dat = g(cdata, "type"), g(cdata, "data")
        x, y, w, h = [int(float(v)) for v in g(g(c, "bounds"), "bounds").split()]
        if typ == "Image":
            im.alpha_composite(img(g(dat, "image"), (w, h)), (x, y))
        elif typ == "Button":
            i = pidx(g(dat, "handleName"))
            bid, cnt = g(dat, "buttonId"), g(dat, "numButtonsInGroup")
            v = int(round(vals.get(i, 0))) if i is not None else 0
            on = (v == bid) if cnt > 1 else (v >= 1 and bid == 1) or (cnt == 1 and bid == 0 and v == 0)
            name = g(dat, "onImage") if on else g(dat, "offImage")
            if name:
                im.alpha_composite(img(name, (w, h)), (x, y))
        elif typ == "Knob":
            i = pidx(g(dat, "handleName"))
            strip = Image.open(os.path.join(skins, g(dat, "filmStrip"))).convert("RGBA")
            n = int(g(dat, "numFrames"))
            fh = strip.size[1] // n
            k = max(0, min(n - 1, int(round(norms.get(i, 0.5) * (n - 1)))))
            im.alpha_composite(strip.crop((0, fh * k, strip.size[0], fh * (k + 1))).resize((w, h), Image.LANCZOS), (x, y))
        elif typ == "XYPad":
            xi, yi = pidx(g(dat, "xPositionHandle")), pidx(g(dat, "yPositionHandle"))
            dot = Image.open(os.path.join(skins, g(dat, "image"))).convert("RGBA")
            fx, fy = norms.get(xi, 0.5), norms.get(yi, 0.5)
            cx, cy = x + fx * w, y + (1.0 - fy) * h
            im.alpha_composite(dot, (int(cx - dot.size[0] / 2), int(cy - dot.size[1] / 2)))
        elif typ == "Label":
            ts = g(dat, "textStyle")
            font = g(ts, "font")
            colour = argb(g(ts, "colour"))
            just = g(ts, "justification") or "left verticallyCentred"
            if g(dat, "type") == "Text":
                txt = g(dat, "text") or ""
            else:
                txt = texts.get(pidx(g(dat, "handleName")), "")
            if g(ts, "case") == "Upper":
                txt = txt.upper()
            f = fonts.get(g(font, "style"), float(g(font, "height")))
            tw = d.textlength(txt, font=f)
            while tw > w and len(txt) > 1:       # the MPC clips long text; trim like it does
                txt = txt[:-1]
                tw = d.textlength(txt, font=f)
            if "centred" in just and "verticallyCentred" != just.split()[0] and just.split()[0] in ("centred", "horizontallyCentred"):
                tx = x + (w - tw) / 2
            elif just.startswith("right"):
                tx = x + w - tw
            else:
                tx = x
            d.text((tx, y + h / 2), txt, fill=colour, font=f, anchor="lm")
    return im.convert("RGB")


# ------------------------------------------------------------------------------- tile (270 x 110)

def tile(fonts_dir, out_png, scale=4):
    """Constellation tile for the MPC Instruments browser: deep-space field, an orbit of eight planets
    joined into a constellation, the name in the MPC's own font."""
    TW, TH = 270 * scale, 110 * scale
    rnd = random.Random(11)
    im = Image.new("RGB", (TW, TH), (6, 5, 14))
    px = im.load()
    # nebula gradient
    for yy in range(TH):
        for xx in range(0, TW):
            u, v = xx / TW, yy / TH
            r = 10 + 40 * math.exp(-((u - 0.78) ** 2 / 0.05 + (v - 0.35) ** 2 / 0.12))
            g_ = 6 + 14 * math.exp(-((u - 0.2) ** 2 / 0.08 + (v - 0.9) ** 2 / 0.15))
            b = 22 + 70 * math.exp(-((u - 0.78) ** 2 / 0.08 + (v - 0.4) ** 2 / 0.2)) + 40 * math.exp(-((u - 0.15) ** 2 / 0.05 + (v - 0.2) ** 2 / 0.2))
            px[xx, yy] = (int(min(255, r + 30 * math.exp(-((u - 0.65) ** 2 / 0.02 + (v - 0.6) ** 2 / 0.06)))), int(min(255, g_)), int(min(255, b)))
    layer = Image.new("RGBA", (TW, TH), (0, 0, 0, 0))
    d = ImageDraw.Draw(layer)
    for _ in range(260):   # stars
        sx, sy = rnd.uniform(0, TW), rnd.uniform(0, TH)
        rr = rnd.choice([1, 1, 1, 2, 2, 3]) * scale * 0.45
        a = rnd.randint(90, 255)
        d.ellipse((sx - rr, sy - rr, sx + rr, sy + rr), fill=(255, 250, 235, a))
    im = Image.alpha_composite(im.convert("RGBA"), layer)

    cols = [(255, 112, 168), (255, 170, 72), (255, 226, 96), (130, 236, 140), (72, 220, 230), (96, 150, 255), (168, 112, 255), (236, 120, 236)]
    # constellation: eight planets on an arc on the right, joined by thin lines
    cx, cy, rad = TW * 0.80, TH * 0.56, TH * 0.36
    pts = []
    for k in range(8):
        a = math.radians(200 - k * 31 + rnd.uniform(-6, 6))
        rr = rad * rnd.uniform(0.75, 1.12)
        pts.append((cx + rr * math.cos(a) * 1.25, cy - rr * math.sin(a) * 0.95))
    glow = Image.new("RGBA", (TW, TH), (0, 0, 0, 0))
    gd = ImageDraw.Draw(glow)
    for k in range(7):
        gd.line([pts[k], pts[k + 1]], fill=(200, 220, 255, 150), width=int(1.2 * scale))
    for k, (x0, y0) in enumerate(pts):
        r = (7 + (k % 3) * 2.5) * scale * 0.8
        gd.ellipse((x0 - r * 2.2, y0 - r * 2.2, x0 + r * 2.2, y0 + r * 2.2), fill=cols[k] + (70,))
    glow = glow.filter(ImageFilter.GaussianBlur(5 * scale))
    im = Image.alpha_composite(im, glow)
    d = ImageDraw.Draw(im)
    for k in range(7):
        d.line([pts[k], pts[k + 1]], fill=(215, 225, 255, 170), width=max(1, int(0.9 * scale)))
    for k, (x0, y0) in enumerate(pts):
        r = (7 + (k % 3) * 2.5) * scale * 0.8
        c = cols[k]
        d.ellipse((x0 - r, y0 - r, x0 + r, y0 + r), fill=c + (255,))
        hl = r * 0.45   # highlight
        d.ellipse((x0 - r * 0.55 - hl / 2, y0 - r * 0.55 - hl / 2, x0 - r * 0.55 + hl / 2, y0 - r * 0.55 + hl / 2), fill=(255, 255, 255, 170))
        if k == 3:  # a ringed planet
            d.ellipse((x0 - r * 1.9, y0 - r * 0.55, x0 + r * 1.9, y0 + r * 0.55), outline=(255, 240, 200, 230), width=max(1, int(1.1 * scale)))

    f_name = ImageFont.truetype(os.path.join(fonts_dir, "TitilliumWeb-Black.ttf"), int(34 * scale))
    f_brand = ImageFont.truetype(os.path.join(fonts_dir, "TitilliumWeb-Bold.ttf"), int(12 * scale))
    f_sub = ImageFont.truetype(os.path.join(fonts_dir, "TitilliumWeb-SemiBold.ttf"), int(11 * scale))
    tx, ty = 12 * scale, 40 * scale
    title = "CONSTELLATION"
    # shrink the name to fit the left part of the tile
    size = 34
    while d.textlength(title, font=f_name) > TW * 0.86 and size > 18:
        size -= 1
        f_name = ImageFont.truetype(os.path.join(fonts_dir, "TitilliumWeb-Black.ttf"), int(size * scale))
    shadow = Image.new("RGBA", (TW, TH), (0, 0, 0, 0))
    sd = ImageDraw.Draw(shadow)
    sd.text((tx, ty + 6 * scale), title, font=f_name, fill=(255, 90, 200, 230), anchor="lm")
    shadow = shadow.filter(ImageFilter.GaussianBlur(4 * scale))
    im = Image.alpha_composite(im, shadow)
    d = ImageDraw.Draw(im)
    # gradient text: draw into a mask, fill with a gradient
    mask = Image.new("L", (TW, TH), 0)
    ImageDraw.Draw(mask).text((tx, ty + 6 * scale), title, font=f_name, fill=255, anchor="lm")
    grad = Image.new("RGBA", (TW, TH))
    gp = grad.load()
    for yy in range(TH):
        for xx in range(TW):
            u = xx / TW
            gp[xx, yy] = (int(255 - 60 * u), int(236 - 40 * u + 20 * (yy / TH)), int(160 + 95 * u), 255)
    im.paste(grad, (0, 0), mask)
    d = ImageDraw.Draw(im)
    d.text((tx + 1 * scale, 16 * scale), "ECHOSCAPE", font=f_brand, fill=(120, 230, 240), anchor="lm")
    d.text((tx + 1 * scale, 92 * scale), "ONE-SHOT RANDOMISER  •  ALWAYS IN KEY", font=f_sub, fill=(236, 226, 250), anchor="lm")
    d.rounded_rectangle((1, 1, TW - 2, TH - 2), radius=6 * scale, outline=(120, 110, 200), width=max(1, scale))
    out = im.convert("RGB").resize((270, 110), Image.LANCZOS)
    out.save(out_png)
    return out


# ------------------------------------------------------------------- tiles for other ECHOSCAPE plugins

def _title_block(im, fonts_dir, scale, title, brand, tagline, grad_a, grad_b, glow, brand_col, max_w=0.86):
    TW, TH = im.size
    d = ImageDraw.Draw(im)
    size = 34
    f_name = ImageFont.truetype(os.path.join(fonts_dir, "TitilliumWeb-Black.ttf"), int(size * scale))
    while d.textlength(title, font=f_name) > TW * max_w and size > 18:
        size -= 1
        f_name = ImageFont.truetype(os.path.join(fonts_dir, "TitilliumWeb-Black.ttf"), int(size * scale))
    tx, ty = 12 * scale, 46 * scale
    sh = Image.new("RGBA", (TW, TH), (0, 0, 0, 0))
    ImageDraw.Draw(sh).text((tx, ty), title, font=f_name, fill=glow + (235,), anchor="lm")
    im = Image.alpha_composite(im, sh.filter(ImageFilter.GaussianBlur(4 * scale)))
    mask = Image.new("L", (TW, TH), 0)
    ImageDraw.Draw(mask).text((tx, ty), title, font=f_name, fill=255, anchor="lm")
    grad = Image.new("RGBA", (TW, TH))
    gd = ImageDraw.Draw(grad)
    for xx in range(TW):
        u = xx / TW
        gd.line([(xx, 0), (xx, TH)], fill=tuple(int(grad_a[k] + (grad_b[k] - grad_a[k]) * u) for k in range(3)) + (255,))
    im.paste(grad, (0, 0), mask)
    d = ImageDraw.Draw(im)
    f_brand = ImageFont.truetype(os.path.join(fonts_dir, "TitilliumWeb-Bold.ttf"), int(12 * scale))
    f_sub = ImageFont.truetype(os.path.join(fonts_dir, "TitilliumWeb-SemiBold.ttf"), int(11 * scale))
    d.text((tx + scale, 16 * scale), brand, font=f_brand, fill=brand_col, anchor="lm")
    d.text((tx + scale, 92 * scale), tagline, font=f_sub, fill=(236, 230, 250), anchor="lm")
    return im


def tile_akiba(fonts_dir, out_png, scale=4):
    """AKIBA: a neon Tokyo street at night - skyline, lit windows, a tower, katakana signs."""
    TW, TH = 270 * scale, 110 * scale
    rnd = random.Random(23)
    im = Image.new("RGBA", (TW, TH), (8, 4, 18, 255))
    d = ImageDraw.Draw(im)
    for yy in range(TH):   # sky: indigo to magenta haze at the horizon
        v = yy / TH
        d.line([(0, yy), (TW, yy)], fill=(int(10 + 60 * v ** 2), int(4 + 8 * v), int(24 + 40 * v), 255))
    # skyline
    x = int(TW * 0.55)
    while x < TW:
        bw = rnd.randint(14, 34) * scale
        bh = rnd.randint(28, 78) * scale
        top = TH - bh
        d.rectangle((x, top, x + bw, TH), fill=(14, 10, 30, 255))
        for wy in range(top + 4 * scale, TH - 3 * scale, 5 * scale):
            for wx in range(x + 3 * scale, x + bw - 3 * scale, 5 * scale):
                if rnd.random() < 0.33:
                    c = rnd.choice([(255, 80, 200), (60, 230, 255), (255, 220, 90), (190, 120, 255)])
                    d.rectangle((wx, wy, wx + 2 * scale, wy + 2 * scale), fill=c + (rnd.randint(120, 230),))
        x += bw + rnd.randint(1, 4) * scale
    # tower
    tx0 = TW * 0.86
    d.line([(tx0, TH * 0.08), (tx0 - 14 * scale, TH)], fill=(255, 120, 60, 220), width=scale)
    d.line([(tx0, TH * 0.08), (tx0 + 14 * scale, TH)], fill=(255, 120, 60, 220), width=scale)
    for k in range(1, 9):
        yy = TH * 0.08 + k * (TH * 0.92) / 9
        half = (yy - TH * 0.08) / (TH * 0.92) * 14 * scale
        d.line([(tx0 - half, yy), (tx0 + half, yy)], fill=(255, 120, 60, 170), width=max(1, scale // 2))
    # neon katakana signs, with glow
    glow = Image.new("RGBA", (TW, TH), (0, 0, 0, 0))
    jp = None
    for path in ("/usr/share/fonts/opentype/noto/NotoSansCJK-Black.ttc", "/usr/share/fonts/opentype/noto/NotoSansCJK-Bold.ttc"):
        if os.path.exists(path):
            jp = ImageFont.truetype(path, int(20 * scale))
            break
    signs = [("アキバ", TW * 0.63, TH * 0.30, (255, 70, 200)), ("夜", TW * 0.77, TH * 0.62, (60, 230, 255))]
    if jp is not None:
        gdraw = ImageDraw.Draw(glow)
        for txt, sx, sy, c in signs:
            gdraw.text((sx, sy), txt, font=jp, fill=c + (255,), anchor="mm")
        im = Image.alpha_composite(im, glow.filter(ImageFilter.GaussianBlur(5 * scale)))
        im = Image.alpha_composite(im, glow)
    # rain
    d = ImageDraw.Draw(im)
    for _ in range(120):
        rx, ry = rnd.uniform(0, TW), rnd.uniform(0, TH)
        d.line([(rx, ry), (rx - 2 * scale, ry + 7 * scale)], fill=(160, 200, 255, 60), width=1)
    im = _title_block(im, fonts_dir, scale, "AKIBA", "ECHOSCAPE",
                      "8-SLOT MULTI-FX  •  26 EFFECTS", (255, 90, 210), (80, 230, 255), (255, 40, 180), (80, 230, 255), max_w=0.5)
    d = ImageDraw.Draw(im)
    d.rounded_rectangle((1, 1, TW - 2, TH - 2), radius=6 * scale, outline=(255, 70, 200), width=max(1, scale))
    im.convert("RGB").resize((270, 110), Image.LANCZOS).save(out_png)


def tile_contour(fonts_dir, out_png, scale=4):
    """Contour: topographic contour lines and a step-gate envelope drawn across them."""
    TW, TH = 270 * scale, 110 * scale
    im = Image.new("RGBA", (TW, TH), (8, 16, 24, 255))
    d = ImageDraw.Draw(im)
    # topographic rings around two peaks
    peaks = [(TW * 0.70, TH * 0.45, 1.0), (TW * 0.95, TH * 0.95, 0.7)]
    for k in range(26, 0, -1):
        for (cx, cy, h) in peaks:
            r = k * 9 * scale * h
            c = (40 + k * 3, 120 + k * 4, 130 + k * 3)
            d.ellipse((cx - r * 1.5, cy - r, cx + r * 1.5, cy + r), outline=c + (120,), width=max(1, scale // 2))
    # the envelope: a stepped gate in teal with yellow nodes
    steps = [0.85, 0.35, 0.7, 0.2, 0.85, 0.55, 0.95, 0.35, 0.8]
    x0, x1, base, top = TW * 0.60, TW * 0.97, TH * 0.86, TH * 0.14
    bw = (x1 - x0) / len(steps)
    glow = Image.new("RGBA", (TW, TH), (0, 0, 0, 0))
    gd = ImageDraw.Draw(glow)
    for i, v in enumerate(steps):
        yy = base - (base - top) * v
        gd.rectangle((x0 + i * bw + scale, yy, x0 + (i + 1) * bw - scale, base), fill=(60, 220, 210, 120))
    im = Image.alpha_composite(im, glow.filter(ImageFilter.GaussianBlur(3 * scale)))
    d = ImageDraw.Draw(im)
    for i, v in enumerate(steps):
        yy = base - (base - top) * v
        d.rectangle((x0 + i * bw + scale, yy, x0 + (i + 1) * bw - scale, base), fill=(40, 170, 170, 200))
        d.rectangle((x0 + i * bw + scale, yy, x0 + (i + 1) * bw - scale, yy + 2 * scale), fill=(255, 255, 255, 230))
        if i % 2 == 0:
            r = 3.2 * scale
            cx = x0 + i * bw + bw / 2
            d.ellipse((cx - r, yy - r, cx + r, yy + r), fill=(255, 226, 70, 255))
    d.line([(x0 + 5.4 * bw, top - 4 * scale), (x0 + 5.4 * bw, base)], fill=(255, 210, 60, 230), width=max(1, scale))
    im = _title_block(im, fonts_dir, scale, "CONTOUR", "ECHOSCAPE", "SHAPER  •  12 MODULES  •  3 BANDS",
                      (120, 240, 230), (255, 230, 110), (40, 200, 190), (255, 210, 80), max_w=0.5)
    d = ImageDraw.Draw(im)
    d.rounded_rectangle((1, 1, TW - 2, TH - 2), radius=6 * scale, outline=(70, 200, 190), width=max(1, scale))
    im.convert("RGB").resize((270, 110), Image.LANCZOS).save(out_png)


TILES = {"constellation": tile, "akiba": tile_akiba, "contour": tile_contour}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--skins", required=True)
    ap.add_argument("--dump", required=True)
    ap.add_argument("--fonts", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--tab", default="PERFORM")
    ap.add_argument("--plugin", default="constellation", choices=sorted(TILES))
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    vals, texts, norms = load_dump(a.dump)
    fonts = Fonts(a.fonts)
    shot = render_tab(a.skins, a.tab, vals, texts, norms, fonts)
    assert shot.size == (W, H), shot.size
    p1 = os.path.join(a.out, "plugin-manager-1280x628.png")
    shot.save(p1)
    p2 = os.path.join(a.out, "mpc-tile-270x110.png")
    TILES[a.plugin](a.fonts, p2)
    print(p1)
    print(p2)


if __name__ == "__main__":
    main()
