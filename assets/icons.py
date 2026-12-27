"""Draws the list's symbols, assets/icons/*.png: python assets/icons.py. White on nothing, 48 x 48. Our own drawings, no game files."""
import math
from pathlib import Path
from PIL import Image, ImageDraw

K = 16                      # drawn this much larger, on a 24 x 24 grid
ON, OFF = 255, 0
out = Path(__file__).parent / "icons"


def draw(name, f):
    im = Image.new("L", (24 * K, 24 * K), 0)
    d = ImageDraw.Draw(im)

    class P:
        def line(self, *p, w=1.8, c=ON):
            q = [(x * K, y * K) for x, y in p]
            d.line(q, fill=c, width=int(w * K), joint="curve")
            for x, y in q:
                d.ellipse([x - w * K / 2, y - w * K / 2, x + w * K / 2, y + w * K / 2], fill=c)

        def poly(self, *p, c=ON): d.polygon([(x * K, y * K) for x, y in p], fill=c)
        def dot(self, x, y, r, c=ON): d.ellipse([(x - r) * K, (y - r) * K, (x + r) * K, (y + r) * K], fill=c)
        def ring(self, x, y, r, w=1.8): d.ellipse([(x - r) * K, (y - r) * K, (x + r) * K, (y + r) * K], outline=ON, width=int(w * K))
        def box(self, a, b, c, e, r=1.5, fill=None, w=1.8, col=ON):
            d.rounded_rectangle([a * K, b * K, c * K, e * K], radius=r * K, fill=col if fill else None, outline=None if fill else col, width=int(w * K))

    f(P())
    a = im.resize((48, 48), Image.LANCZOS)
    Image.merge("LA", (Image.new("L", a.size, 255), a)).convert("RGBA").save(out / f"{name}.png", optimize=True)


def gear(p, x, y, r, teeth):
    p.poly(*[(x + math.cos(t) * q, y + math.sin(t) * q) for i in range(teeth) for t, q in
             [((i + o) * 2 * math.pi / teeth, r if k else r * .74) for o, k in ((-.3, 0), (-.2, 1), (.2, 1), (.3, 0))]])
    p.dot(x, y, r * .36, OFF)


def sliders(p):
    for y, x in ((6, 15), (12, 8), (18, 13)): p.line((3, y), (21, y), w=1.5); p.dot(x, y, 2.7)
def listing(p):
    for y in (6, 12, 18): p.dot(4.5, y, 1.5); p.line((9, y), (20.5, y))
def camera(p): p.box(2.5, 6.5, 15.5, 17.5, fill=1); p.poly((16.5, 10.5), (21.5, 7.5), (21.5, 16.5), (16.5, 13.5))
def wave(p):
    for x, h in ((3.5, 2), (7.75, 6), (12, 9), (16.25, 5), (20.5, 2)): p.line((x, 12 - h), (x, 12 + h))
def speech(p):
    p.box(2.5, 4, 21.5, 16, r=3, fill=1); p.poly((7, 15), (7, 21), (13, 15))
    for x in (8, 12, 16): p.dot(x, 10, 1.2, OFF)
def pad(p):
    p.box(2, 7, 22, 17.5, r=5, fill=1); p.line((5.3, 12), (9.3, 12), w=1.5, c=OFF); p.line((7.3, 10), (7.3, 14), w=1.5, c=OFF); p.dot(15.2, 13.4, 1.25, OFF); p.dot(18, 10.8, 1.25, OFF)
def mouse(p): p.box(6.5, 2.5, 17.5, 21.5, r=5.5); p.line((12, 6.5), (12, 10))
def save(p): p.line((12, 3), (12, 14)); p.line((7, 9.5), (12, 14.5), (17, 9.5)); p.line((3.5, 15.5), (3.5, 20.5), (20.5, 20.5), (20.5, 15.5))
def swap(p): p.line((4, 8), (20, 8)); p.line((15.5, 3.5), (20, 8), (15.5, 12)); p.line((20, 16.5), (4, 16.5)); p.line((8.5, 12.3), (4, 16.5), (8.5, 21))
def land(p): p.box(2.5, 4, 21.5, 20, r=2); p.poly((4, 18.5), (9.5, 10.5), (13, 15), (15.5, 12.3), (20, 18.5)); p.dot(16.3, 8.3, 1.6)
def archive(p): p.box(2.5, 4, 21.5, 9, r=1, fill=1); p.box(4, 10.2, 20, 20.5, r=1, fill=1); p.line((9.5, 13.5), (14.5, 13.5), c=OFF)
def plugin(p): p.box(5, 9, 19, 16, r=3, fill=1); p.line((8.8, 3.5), (8.8, 9)); p.line((15.2, 3.5), (15.2, 9)); p.line((12, 15), (12, 21), w=2.2)
def restart(p):
    p.ring(12, 12.5, 8); p.poly((12, 12.5), (13, 1), (24, 1), (24, 9), c=OFF); p.poly((11.5, .6), (18.3, 5.2), (11.5, 9.6))


for name, f in {
    "sliders": sliders, "list": listing, "camera": camera, "wave": wave, "speech": speech, "pad": pad, "mouse": mouse, "save": save, "swap": swap, "land": land, "archive": archive, "plugin": plugin, "restart": restart,
    "arrow": lambda p: (p.line((5, 19), (19, 5), w=2.2), p.line((9, 5), (19, 5), (19, 15), w=2.2)),
    "check": lambda p: p.line((4, 13), (9.5, 18.5), (20.5, 6), w=2.6),
    "gears": lambda p: (gear(p, 9.2, 13.8, 7.6, 8), gear(p, 18.3, 5.9, 4.6, 7)),
    "diamond": lambda p: (p.poly((12, 2.5), (20.5, 12), (12, 21.5), (3.5, 12)), p.poly((12, 7), (16.4, 12), (12, 17), (7.6, 12), c=OFF)),
    "script": lambda p: (p.line((8, 6), (2.8, 12), (8, 18), w=2), p.line((16, 6), (21.2, 12), (16, 18), w=2), p.line((13.6, 5), (10.4, 19), w=1.7)),
    "search": lambda p: (p.ring(10, 10, 7, 2), p.line((15.3, 15.3), (20.8, 20.8), w=2.6)),
}.items():
    draw(name, f)
