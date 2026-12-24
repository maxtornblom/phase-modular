#!/usr/bin/env python3
"""Draws the hardware of the rack (knobs, jacks, screws, switches, fader caps, rails) into native/app/art/*.png.

The colours come from native/app/Skin.qml (`finishes`, `canvas`, `rail`), so run this again after changing them there.
Needs numpy and Pillow. Sizes are in rack units; every picture is drawn large and sampled down.
"""
import re
from pathlib import Path

import numpy as np
from PIL import Image

APP = Path(__file__).resolve().parent.parent / "native" / "app"
OUT = APP / "art"
THEME = (APP / "Skin.qml").read_text()
LIGHT = np.array([-0.45, -0.89])  # where the light comes from (x right, y down)


def rgb(h):
    h = h.lstrip("#")
    return np.array([int(h[i : i + 2], 16) for i in (0, 2, 4)]) / 255


class Art:
    """A picture w x h units, its origin in the middle; layers are painted over each other with an alpha mask."""

    def __init__(self, w, h, px, over=4):
        self.over, self.size = over, (round(w * px), round(h * px))
        s = px * over
        self.s = s
        y, x = np.mgrid[0 : self.size[1] * over, 0 : self.size[0] * over]
        self.x, self.y = (x + 0.5) / s - w / 2, (y + 0.5) / s - h / 2
        self.r, self.a = np.hypot(self.x, self.y), np.arctan2(self.y, self.x)
        self.c, self.al = np.zeros(self.x.shape + (3,)), np.zeros(self.x.shape)

    def edge(self, d):  # signed distance (negative inside) -> coverage
        return np.clip(0.5 - d * self.s, 0, 1)

    def paint(self, mask, colour, shade=1.0):
        col = np.clip(np.asarray(colour) * np.expand_dims(np.broadcast_to(shade, mask.shape), 2), 0, 1)
        m = np.expand_dims(mask, 2)
        a = mask + self.al * (1 - mask)
        self.c = np.where(a[..., None] > 0, (col * m + self.c * np.expand_dims(self.al, 2) * (1 - m)) / np.maximum(a, 1e-9)[..., None], 0)
        self.al = a

    def shadow(self, d, blur, strength):
        self.paint(np.clip(1 - np.maximum(d, 0) / blur, 0, 1) ** 2 * strength, (0, 0, 0))

    def glow(self, amount, mask):  # light added on what is there
        self.c = np.clip(self.c + np.expand_dims(amount * mask, 2), 0, 1)

    def save(self, name):
        im = np.dstack([self.c * self.al[..., None], self.al])  # premultiplied while it is sampled down
        o = self.over
        im = im.reshape(self.size[1], o, self.size[0], o, 4).mean(axis=(1, 3))
        im[..., :3] /= np.maximum(im[..., 3:], 1e-9)
        Image.fromarray((np.clip(im, 0, 1) * 255 + 0.5).astype("uint8"), "RGBA").save(OUT / (name + ".png"), optimize=True)


def lit(a, r_in=None):
    """How much a slope that leans outwards faces the light, -1..1."""
    return (a.x * LIGHT[0] + a.y * LIGHT[1]) / np.maximum(a.r, 1e-6)


def ticks(a, r0, r1, n, width, colour, strong=()):
    for i in range(n):
        t = np.radians(-135 + 270 * i / (n - 1))
        ux, uy = np.sin(t), -np.cos(t)
        along, across = a.x * ux + a.y * uy, np.abs(-a.x * uy + a.y * ux)
        w = width * (1.35 if i in strong else 1)
        d = np.maximum(across - w / 2, np.maximum(r0 - along, along - (r1 if i in strong or not strong else r1 - (r1 - r0) * 0.3)))
        a.paint(a.edge(d), colour)


def knob_body(a, R, f, flutes):
    """A fluted knob seen from above: skirt, fluted rim, a flat cap with a turned edge."""
    body, cap = rgb(f["knob"]), rgb(f["cap"])
    dark = body.mean() < 0.35
    a.shadow(np.hypot(a.x - R * 0.02, a.y - R * 0.14) - R * 0.9, R * 0.36, 0.55)
    wave = np.cos(a.a * flutes)
    rim = a.r - (R + R * 0.022 * wave - R * 0.022)
    slope = lit(a)
    a.paint(a.edge(rim), body, (0.72 if not dark else 0.8) + 0.30 * slope + 0.13 * wave + 0.10 * np.roll(wave, 0) * slope)
    if dark:
        a.glow(np.clip(slope, 0, 1) * 0.13 * (0.6 + 0.4 * wave), a.edge(rim))
    a.paint(a.edge(rim) * np.clip((a.r - R * 0.95) / (R * 0.05), 0, 1) * 0.45, (0, 0, 0))  # the lower edge
    C = R * 0.76
    a.paint(a.edge(a.r - C - R * 0.035), body, 0.55)  # the groove round the cap
    a.paint(a.edge(a.r - C), cap, 1.02 - 0.10 * a.y / C)
    ring = np.exp(-(((a.r - C + R * 0.035) / (R * 0.03)) ** 2)) * a.edge(a.r - C)
    a.glow(ring * (0.20 * slope + 0.03), 1)
    a.glow(np.exp(-((a.r / (C * 0.9)) ** 2)) * 0.02 - 0.0, a.edge(a.r - C))


def knobs(name, f):
    small = Art(48, 48, 4)
    ticks(small, 18.2, 22.2, 3, 1.5, rgb(f["print"]))
    knob_body(small, 15.6, f, 22)
    small.save("knob-" + name)
    big = Art(84, 84, 4)
    ticks(big, 33.2, 39.5, 11, 1.4, rgb(f["print"]), (0, 5, 10))
    knob_body(big, 30, f, 34)
    big.save("big-" + name)

    # a selector: a round skirt that stays, a chicken-head pointer that turns
    skirt = Art(48, 48, 4)
    skirt.shadow(np.hypot(skirt.x, skirt.y - 2) - 13, 6, 0.5)
    skirt.paint(skirt.edge(skirt.r - 14.4), rgb(f["knob"]), 0.66 + 0.2 * lit(skirt))
    skirt.paint(skirt.edge(skirt.r - 13.2), rgb(f["knob"]), 0.86)
    skirt.save("skirt-" + name)
    head = Art(48, 48, 4)
    t = np.clip((head.y + 17.6) / 31, 0, 1)  # 0 at the tip (up), 1 at the tail
    half = 1.7 + 5.6 * np.sin(np.minimum(t * 1.12, 1) * np.pi / 2) ** 1.1
    d = np.maximum(np.abs(head.x) - half, np.maximum(-17.6 - head.y, np.hypot(head.x * 0.9, np.maximum(head.y - 5, 0)) - 8.6 * (head.y > 5) - 99 * (head.y <= 5)))
    head.paint(np.clip(1 - np.maximum(d, 0) / 1.8, 0, 1) * 0.35, (0, 0, 0))
    head.paint(head.edge(d), rgb(f["knob"]), 0.78)
    head.paint(head.edge(d + 1.3), rgb(f["cap"]), 1.08)
    head.paint(head.edge(np.maximum(np.abs(head.x) - 1.1, np.maximum(-16.8 - head.y, head.y - 1))), rgb(f["line"]))
    head.save("head-" + name)

    cap = Art(30, 18, 5)
    box = lambda w, h, r, dy=0: np.hypot(np.maximum(np.abs(cap.x) - w / 2 + r, 0), np.maximum(np.abs(cap.y - dy) - h / 2 + r, 0)) - r
    cap.shadow(box(24, 11, 2, 1.6), 3.2, 0.55)
    cap.paint(cap.edge(box(24, 12, 1.8)), rgb(f["knob"]), 0.62)
    cap.paint(cap.edge(box(22.6, 10.4, 1.2, -0.3)), rgb(f["cap"]), 1.05 - 0.05 * cap.y)
    cap.paint(cap.edge(box(22.6, 3.4, 0.5)), rgb(f["knob"]), 0.7)
    cap.paint(cap.edge(box(22.6, 1.9, 0.3)), rgb(f["line"]))
    cap.save("cap-" + name)


def hexagon(a, R, turn=0.0):
    t = np.arctan2(a.y, a.x) + turn
    k = np.pi / 3
    return a.r * np.cos((t % k) - k / 2) - R * np.cos(k / 2)


def chrome(a, base=0.74, contrast=0.24):
    """Bright metal: light and dark bands round the turn."""
    return base + contrast * np.cos(2 * (a.a - np.radians(-117))) * 0.55 + contrast * 0.6 * lit(a)


def metal():
    white = np.ones(3)
    j = Art(32, 32, 6)
    j.shadow(np.hypot(j.x, j.y - 1.6) - 11.5, 4.5, 0.6)
    nut = np.maximum(hexagon(j, 13.8, np.radians(12)), j.r - 13.1)
    j.paint(j.edge(nut), white, chrome(j, 0.60, 0.22))
    j.paint(j.edge(nut + 0.8), white, chrome(j, 0.76, 0.2))
    j.paint(j.edge(j.r - 9.6), white, 0.36)
    j.paint(j.edge(j.r - 9.0), white, chrome(j, 0.80, 0.26))
    j.paint(j.edge(j.r - 7.1), white, 0.30)
    j.paint(j.edge(j.r - 6.5), np.array([0.05, 0.05, 0.055]), 1)
    j.glow(np.clip((j.y - 2) / 5, 0, 1) * 0.10, j.edge(j.r - 6.2))
    j.save("jack")

    for n, turn in (("a", 28), ("b", -52)):
        s = Art(14, 14, 8)
        s.shadow(np.hypot(s.x, s.y - 0.8) - 4.8, 1.8, 0.5)
        s.paint(s.edge(s.r - 5.3), white, 0.48 + 0.14 * lit(s))
        s.paint(s.edge(s.r - 4.7), white, chrome(s, 0.76, 0.14))
        c, q = np.cos(np.radians(turn)), np.sin(np.radians(turn))
        across, along = np.abs(-s.x * q + s.y * c), np.abs(s.x * c + s.y * q)
        s.paint(s.edge(np.maximum(across - 0.85, along - 4.2)), white, 0.22)
        s.save("screw-" + n)

    for n, up in (("on", -1), ("off", 1)):
        t = Art(28, 36, 5)
        t.shadow(np.hypot(t.x, t.y - 1.5) - 8.6, 3.6, 0.55)
        nut = np.maximum(hexagon(t, 10.6), t.r - 10.1)
        t.paint(t.edge(nut), white, chrome(t, 0.56, 0.2))
        t.paint(t.edge(nut + 0.7), white, chrome(t, 0.72, 0.18))
        t.paint(t.edge(t.r - 6.6), white, 0.30)
        t.paint(t.edge(t.r - 5.9), white, chrome(t, 0.66, 0.2))
        t.paint(t.edge(t.r - 4.4), white, 0.16)
        along = t.y * up  # the lever, thicker towards its end
        w = 2.1 + 1.7 * np.clip(along / 13, 0, 1)
        end = np.hypot(t.x, np.maximum(along - 11, 0))
        lever = np.where(along > 11, end - 3.6, np.maximum(np.abs(t.x) - w, -along - 1.5))
        shade = np.hypot(np.maximum(np.abs(t.x - 0.8) - 2, 0), np.maximum(np.abs(t.y - 1.2 - up * 6.5) - 5.4, 0)) - 1.5
        t.shadow(shade, 2.4, 0.4)
        t.paint(t.edge(lever), white, 0.42)
        t.paint(t.edge(lever + 0.55), white, 0.90 - 0.30 * np.clip((t.x + 1.2) / 3.4, -0.2, 1) ** 2 + 0.06 * (t.x < 0))
        t.save("toggle-" + n)


def rails(name, canvas, rail):
    """One HP of the case, a row and the rails under it: tiled over the whole rack. y = 0 is the top of a row."""
    HP, ROW, GAP, px = 20, 504, 44, 3
    a = Art(HP, ROW + GAP, px)
    y, x = a.y + (ROW + GAP) / 2, a.x
    c, r = rgb(canvas), rgb(rail)
    a.paint(np.ones_like(y), c, 1 - 0.32 * np.exp(-y / 16) - 0.12 * np.exp(-(ROW - y) / 10))
    for top, flip in ((ROW, 1), (ROW + GAP / 2, -1)):
        h = GAP / 2 - 0.6
        t = y - top
        inside = a.edge(np.maximum(-t, t - h))
        v = t / h if flip > 0 else 1 - t / h
        shade = 1.0 - 0.10 * v + 0.10 * np.exp(-(((v - 0.12) / 0.05) ** 2)) - 0.16 * np.exp(-(((v - 0.86) / 0.05) ** 2)) - 0.12 * np.exp(-(((v - 0.24) / 0.03) ** 2))
        a.paint(inside, r, shade)
        a.paint(a.edge(np.maximum(-t, t - 0.7)) * 0.7, np.ones(3), 1)  # the lit upper edge
        a.paint(a.edge(np.maximum(h - 0.9 - t, t - h)) * 0.55, (0, 0, 0))
        cy = top + h * (0.53 if flip > 0 else 0.47)  # a threaded hole in every HP
        d = np.hypot(x, y - cy)
        a.paint(a.edge(d - 3.9), r, 0.62 + 0.25 * (y - cy) / 3.9)
        a.paint(a.edge(d - 3.0), c, 0.35)
    a.paint(a.edge(np.abs(y - ROW - GAP / 2 + 0.3) - 0.45), (0, 0, 0))
    a.save("rails-" + name)


def brushed():
    """Fine horizontal strokes over a panel, white and black at a few per cent."""
    g = np.random.default_rng(4)
    n = g.normal(size=(256, 256))
    f = np.fft.rfft(n, axis=1) * np.exp(-(np.arange(129) / 5.0) ** 2)
    n = np.fft.irfft(f, axis=1)
    n = n / n.std()
    im = np.zeros((256, 256, 4))
    im[..., :3] = (n > 0)[..., None]
    im[..., 3] = np.clip(np.abs(n) * 0.009, 0, 0.03)
    Image.fromarray((im * 255 + 0.5).astype("uint8"), "RGBA").save(OUT / "brushed.png", optimize=True)


def main():
    OUT.mkdir(exist_ok=True)
    found = re.findall(r"(\w+):\s*\{ (panel: .*?) \}", THEME)
    for name, body in found:
        knobs(name, dict(re.findall(r"(\w+): \"(#\w+)\"", body)))
    knobs("plain", dict(knob="#44474C", cap="#5A5E64", line="#F2F0EA", print="#8D9196"))  # on the charcoal window
    metal()
    for key, i in (("grey", 0), ("black", 1)):
        pick = lambda n: re.findall(r'"(#\w+)"', re.search(r"color %s: fog \? (.*)" % n, THEME).group(1))[i]
        rails(key, pick("canvas"), pick("rail"))
    brushed()
    print(len(list(OUT.glob("*.png"))), "pictures,", [n for n, _ in found])


main()
