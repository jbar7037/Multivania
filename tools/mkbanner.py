#!/usr/bin/env python3
# Multivania. Copyright (C) 2026 the Multivania contributors.
# SPDX-License-Identifier: GPL-3.0-or-later (see LICENSE). This program comes with ABSOLUTELY NO WARRANTY.
# Draws the README banner (docs/images/banner.png): an original design, a castle on a hill
# under a red moon with eight small adventurers in the players' colours.
# Usage: python3 tools/mkbanner.py   (needs Pillow and GNU FreeFont, package fonts-freefont-ttf)
import os, random
from PIL import Image, ImageDraw, ImageFilter, ImageFont

W, H = 1280, 400
here = os.path.dirname(os.path.abspath(__file__))
out = os.path.join(here, '..', 'docs', 'images', 'banner.png')
os.makedirs(os.path.dirname(out), exist_ok=True)
FONT_DIR = '/usr/share/fonts/truetype/freefont/'

img = Image.new('RGBA', (W, H))
d = ImageDraw.Draw(img)
for y in range(H):                                   # night sky
    t = y / H
    d.line([(0, y), (W, y)], fill=(int(22 + 120 * t ** 1.7), int(8 + 14 * t), int(40 + 12 * (1 - t)), 255))
random.seed(3)
for _ in range(90):                                  # stars
    x, y = random.randrange(W), random.randrange(int(H * 0.55))
    b = random.randrange(120, 230)
    d.point((x, y), fill=(b, b, min(255, b + 20), 255))

glow = Image.new('RGBA', (W, H), (0, 0, 0, 0))     # moon and glow
ImageDraw.Draw(glow).ellipse([930, 10, 1230, 310], fill=(255, 110, 70, 120))
img.alpha_composite(glow.filter(ImageFilter.GaussianBlur(45)))
d = ImageDraw.Draw(img)
d.ellipse([990, 60, 1170, 240], fill=(236, 92, 64, 255))
d.ellipse([1030, 95, 1068, 128], fill=(214, 78, 56, 255))
d.ellipse([1095, 165, 1140, 205], fill=(214, 78, 56, 255))

ink = (12, 5, 18, 255)
d.pieslice([-300, 300, 1580, 760], 180, 360, fill=ink)        # hill
def tower(x, w, top, roof=True):
    d.rectangle([x, top, x + w, 340], fill=ink)
    for k in range(3):
        bx = x + k * w / 3
        d.rectangle([bx, top - 9, bx + w / 6, top], fill=ink)
    if roof:
        d.polygon([(x - 5, top - 8), (x + w + 5, top - 8), (x + w / 2, top - 60)], fill=ink)
d.rectangle([905, 250, 1135, 340], fill=ink)                  # castle, right side
tower(870, 46, 205); tower(1110, 50, 190); tower(985, 64, 150); tower(940, 34, 225, roof=False)
d.rectangle([1012, 70, 1020, 150], fill=ink)
d.polygon([(1006, 76), (1026, 76), (1016, 40)], fill=ink)
for (x, y) in [(1000, 185), (1022, 185), (885, 240), (1125, 225), (960, 280), (1060, 275)]:
    d.rounded_rectangle([x, y, x + 9, y + 16], radius=4, fill=(255, 190, 90, 255))
def bat(x, y, s):
    d.polygon([(x, y), (x - 30 * s, y - 18 * s), (x - 55 * s, y - 4 * s), (x - 40 * s, y + 2 * s), (x - 28 * s, y - 2 * s),
               (x - 16 * s, y + 10 * s), (x, y + 6 * s), (x + 16 * s, y + 10 * s), (x + 28 * s, y - 2 * s), (x + 40 * s, y + 2 * s),
               (x + 55 * s, y - 4 * s), (x + 30 * s, y - 18 * s)], fill=ink)
bat(820, 120, 0.7); bat(880, 70, 0.5); bat(1220, 300, 0.45)

# eight small adventurers walking toward the castle, in the default player colours
colours = [(240, 170, 40), (80, 200, 80), (90, 150, 255), (190, 90, 230), (230, 200, 40), (225, 60, 50), (70, 210, 220), (250, 110, 180)]
for i, c in enumerate(colours):
    x, y = 470 + i * 46, 348 - abs(3.5 - i) * 4
    d.ellipse([x + 6, y - 44, x + 18, y - 32], fill=c)                 # head
    d.polygon([(x + 4, y - 31), (x + 20, y - 31), (x + 22, y - 12), (x + 2, y - 12)], fill=c)   # cloak
    d.rectangle([x + 5, y - 12, x + 9, y], fill=c); d.rectangle([x + 15, y - 12, x + 19, y], fill=c)   # legs
    d.line([(x + 21, y - 26), (x + 40, y - 34)], fill=c, width=3)    # whip held up

title = ImageFont.truetype(FONT_DIR + 'FreeSerifBold.ttf', 104)
sub = ImageFont.truetype(FONT_DIR + 'FreeSansBold.ttf', 27)
shadow = Image.new('RGBA', (W, H), (0, 0, 0, 0))
ImageDraw.Draw(shadow).text((66, 66), 'MULTIVANIA', font=title, fill=(0, 0, 0, 200))
img.alpha_composite(shadow.filter(ImageFilter.GaussianBlur(6)))
d = ImageDraw.Draw(img)
d.text((60, 58), 'MULTIVANIA', font=title, fill=(245, 232, 214, 255))
d.text((66, 182), 'A native NES recompilation  ·  co-op for up to 8 players', font=sub, fill=(255, 176, 96, 255))
d.text((66, 222), 'macOS  ·  Windows  ·  Linux', font=sub, fill=(215, 200, 225, 255))

mask = Image.new('L', (W, H), 0)                                       # rounded corners
ImageDraw.Draw(mask).rounded_rectangle([0, 0, W - 1, H - 1], radius=28, fill=255)
final = Image.new('RGBA', (W, H), (0, 0, 0, 0))
final.paste(img, (0, 0), mask)
final.save(out)
print('wrote', out)
