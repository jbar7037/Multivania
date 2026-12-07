# Multivania. Copyright (C) 2026 the Multivania contributors.
# SPDX-License-Identifier: GPL-3.0-or-later (see LICENSE). This program comes with ABSOLUTELY NO WARRANTY.
# Draws the project's own app icon (an original design: a castle on a hill under a
# blood moon) and writes mac/icon/AppIcon.png, AppIcon.icns and multivania.ico.
# Usage: python3 tools/mkicon.py
import math, os, random
from PIL import Image, ImageDraw, ImageFilter

S = 1024
here = os.path.dirname(os.path.abspath(__file__))
out = os.path.join(here, '..', 'mac', 'icon')
os.makedirs(out, exist_ok=True)

img = Image.new('RGBA', (S, S), (0, 0, 0, 0))
# rounded-square background with a night-sky gradient
bg = Image.new('RGBA', (S, S))
d = ImageDraw.Draw(bg)
for y in range(S):
    t = y / S
    r = int(30 + 110 * t ** 1.6); g = int(10 + 14 * t); b = int(46 + 10 * (1 - t))
    d.line([(0, y), (S, y)], fill=(r, g, b, 255))
mask = Image.new('L', (S, S), 0)
ImageDraw.Draw(mask).rounded_rectangle([40, 40, S - 40, S - 40], radius=200, fill=255)
img.paste(bg, (0, 0), mask)

# moon with a soft glow
glow = Image.new('RGBA', (S, S), (0, 0, 0, 0))
ImageDraw.Draw(glow).ellipse([470, 150, 890, 570], fill=(255, 120, 80, 150))
glow = glow.filter(ImageFilter.GaussianBlur(60))
img.alpha_composite(Image.composite(glow, Image.new('RGBA', (S, S)), mask))
moon = ImageDraw.Draw(img)
moon.ellipse([540, 220, 820, 500], fill=(236, 92, 64, 255))
moon.ellipse([600, 270, 660, 320], fill=(214, 78, 56, 255))
moon.ellipse([700, 380, 770, 440], fill=(214, 78, 56, 255))

# castle silhouette on a hill
sil = Image.new('L', (S, S), 0)
c = ImageDraw.Draw(sil)
c.pieslice([-200, 760, 1224, 1400], 180, 360, fill=255)          # hill
def tower(x, w, top, roof=True):
    c.rectangle([x, top, x + w, 900], fill=255)
    for k in range(3):                                            # battlements
        bx = x + k * w / 3
        c.rectangle([bx, top - 22, bx + w / 6, top], fill=255)
    if roof:
        c.polygon([(x - 12, top - 20), (x + w + 12, top - 20), (x + w / 2, top - 150)], fill=255)
c.rectangle([250, 640, 780, 900], fill=255)                     # keep
for k in range(9):
    c.rectangle([250 + k * 60, 615, 280 + k * 60, 640], fill=255)
tower(180, 110, 520)
tower(700, 120, 470)
tower(430, 150, 380)
tower(330, 80, 560, roof=False)
tower(610, 70, 540, roof=False)
c.rectangle([495, 270, 515, 380], fill=255)                     # spire
c.polygon([(480, 280), (530, 280), (505, 200)], fill=255)
win = ImageDraw.Draw(img)
img.paste((14, 6, 20, 255), (0, 0), Image.composite(sil, Image.new('L', (S, S), 0), mask))
# lit windows
random.seed(7)
for (x, y) in [(470, 450), (520, 450), (470, 520), (215, 600), (740, 560), (360, 700), (640, 690), (500, 720)]:
    win.rounded_rectangle([x, y, x + 22, y + 40], radius=10, fill=(255, 190, 90, 255))

# a few bats
def bat(x, y, s):
    pts = [(x, y), (x - 30 * s, y - 18 * s), (x - 55 * s, y - 4 * s), (x - 40 * s, y + 2 * s), (x - 28 * s, y - 2 * s),
           (x - 16 * s, y + 10 * s), (x, y + 6 * s), (x + 16 * s, y + 10 * s), (x + 28 * s, y - 2 * s), (x + 40 * s, y + 2 * s),
           (x + 55 * s, y - 4 * s), (x + 30 * s, y - 18 * s)]
    win.polygon(pts, fill=(14, 6, 20, 255))
bat(300, 300, 1.3); bat(420, 200, 0.9); bat(830, 620, 0.8)

png = os.path.join(out, 'AppIcon.png')
img.save(png)
img.save(os.path.join(out, 'AppIcon.icns'), sizes=[(16, 16), (32, 32), (64, 64), (128, 128), (256, 256), (512, 512), (1024, 1024)])
img.save(os.path.join(out, 'multivania.ico'), sizes=[(16, 16), (32, 32), (48, 48), (64, 64), (128, 128), (256, 256)])
print('wrote', out)
