"""Octane - draws the speed dial's pictures into data/Octane/dial. Needs Pillow.

    python tools/dial.py              # writes face.png and seg_00.png .. seg_53.png
    python tools/dial.py preview.png  # also a picture of the dial at a few speeds, put together as the menu does

The numbers here are repeated in src/speedo.cpp: change both.
"""
import math, os, sys
from PIL import Image, ImageDraw, ImageFilter, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, '..', 'data', 'Octane', 'dial')
SIZE, SS = 512, 4                 # the face, and how much larger it's drawn first
SEGS, START, SWEEP = 54, 135.0, 270.0   # degrees, clockwise from the right: the gap is at the bottom
RING, THICK = 0.425, 0.050        # of the size: the middle of the lit ring, its thickness
SEG_BOX = 0.125                   # of the size: a segment's own square picture, its middle in the middle
HOT = 47                          # from this segment on: the hot end
# The logo's purple, blue and cyan.
STOPS = [(0.0, (0x7B, 0x2C, 0xFF)), (0.5, (0x1F, 0x7B, 0xFF)), (1.0, (0x19, 0xF0, 0xFF))]
PINK = (0xFF, 0x3D, 0x9A)


def colour(i):
    if i >= HOT:
        return PINK
    t = i / (HOT - 1)
    for (a, ca), (b, cb) in zip(STOPS, STOPS[1:]):
        if t <= b:
            f = (t - a) / (b - a)
            return tuple(round(x + (y - x) * f) for x, y in zip(ca, cb))
    return STOPS[-1][1]


def mid(i):
    return math.radians(START + SWEEP * (i + 0.5) / SEGS)


def wedge(cx, cy, r, i, half):
    """The outline of segment i around (cx, cy), radius r to the middle of the ring."""
    a0, a1 = mid(i) - half, mid(i) + half
    ro, ri = r + THICK / RING * r / 2, r - THICK / RING * r / 2
    arc = [a0 + (a1 - a0) * k / 8 for k in range(9)]
    return [(cx + ro * math.cos(a), cy + ro * math.sin(a)) for a in arc] + \
           [(cx + ri * math.cos(a), cy + ri * math.sin(a)) for a in reversed(arc)]


HALF = math.radians(SWEEP / SEGS) * 0.39


def face():
    n = SIZE * SS
    c = n / 2
    im = Image.new('RGBA', (n, n), (10, 7, 19, 0))
    d = ImageDraw.Draw(im)
    R = n * 0.492
    d.ellipse([c - R, c - R, c + R, c + R], fill=(10, 7, 19, 214))
    r2 = n * 0.335
    d.ellipse([c - r2, c - r2, c + r2, c + r2], fill=(18, 13, 34, 226))
    for i in range(SEGS):
        d.polygon(wedge(c, c, RING * n, i, HALF), fill=(*[v // 3 for v in colour(i)], 150))
    for k in range(41):  # marks: every eighth of the scale a long one, five to each
        major = k % 5 == 0
        a = math.radians(START + SWEEP * k / 40)
        r0, r1 = n * 0.382, n * (0.350 if major else 0.366)
        w = int(n * (0.0065 if major else 0.003))
        d.line([(c + r0 * math.cos(a), c + r0 * math.sin(a)), (c + r1 * math.cos(a), c + r1 * math.sin(a))],
               fill=(233, 228, 245, 235 if major else 120), width=w)
    # The rim: the ring's colours all the way round, open at the bottom.
    rim = n * 0.484
    for k in range(540):
        a0 = math.radians(START + SWEEP * k / 540)
        a1 = math.radians(START + SWEEP * (k + 1.6) / 540)
        d.line([(c + rim * math.cos(a0), c + rim * math.sin(a0)), (c + rim * math.cos(a1), c + rim * math.sin(a1))],
               fill=(*colour(int(k / 540 * SEGS)), 255), width=int(n * 0.007))
    return im.resize((SIZE, SIZE), Image.LANCZOS)


def segment(i):
    n = round(SIZE * SEG_BOX)
    b = n * SS
    r = RING * SIZE * SS
    cx, cy = b / 2 - r * math.cos(mid(i)), b / 2 - r * math.sin(mid(i))
    pts = wedge(cx, cy, r, i, HALF)
    col = colour(i)
    glow = Image.new('RGBA', (b, b), (*col, 0))
    ImageDraw.Draw(glow).polygon(pts, fill=(*col, 190))
    glow = glow.filter(ImageFilter.GaussianBlur(b * 0.075))
    core = Image.new('RGBA', (b, b), (*col, 0))
    ImageDraw.Draw(core).polygon(pts, fill=(*[round(v + (255 - v) * 0.12) for v in col], 255))
    glow.alpha_composite(core)
    return glow.resize((n, n), Image.LANCZOS)


def preview(path, img, segs):
    bold = 'C:/Windows/Fonts/segoeuib.ttf'
    sheet = Image.new('RGB', (SIZE * 3 + 80, SIZE + 40), (58, 70, 84))
    for at, (speed, top, unit) in enumerate([(0, 200, 'MPH'), (118, 200, 'MPH'), (301, 320, 'KM/H')]):
        im = Image.new('RGBA', (SIZE, SIZE))
        im.alpha_composite(img)
        lit = speed / top * SEGS
        for i in range(SEGS):
            o = max(0.0, min(1.0, lit - i))
            if o > 0:
                s = segs[i].copy()
                s.putalpha(s.getchannel('A').point(lambda v: int(v * o)))
                x = SIZE / 2 + RING * SIZE * math.cos(mid(i)) - s.width / 2
                y = SIZE / 2 + RING * SIZE * math.sin(mid(i)) - s.height / 2
                im.alpha_composite(s, (round(x), round(y)))
        d = ImageDraw.Draw(im)

        def text(t, x, y, size, col):
            d.text((x * SIZE, y * SIZE), t, font=ImageFont.truetype(bold, int(size * SIZE)), fill=col, anchor='mm')
        for k in range(9):
            a = math.radians(START + SWEEP * k / 8)
            text(str(top * k // 8), 0.5 + 0.295 * math.cos(a), 0.5 + 0.295 * math.sin(a), 0.050, (165, 156, 189))
        text(str(speed), 0.5, 0.49, 0.190, (255, 255, 255))
        text(unit, 0.5, 0.625, 0.056, (25, 240, 255))
        text('PEAK %d' % max(speed, 124), 0.5, 0.86, 0.050, (165, 156, 189))
        sheet.paste(im, (20 + at * (SIZE + 20), 20), im)
    sheet.save(path)


def main():
    os.makedirs(OUT, exist_ok=True)
    img, segs = face(), [segment(i) for i in range(SEGS)]
    img.save(os.path.join(OUT, 'face.png'), optimize=True)
    for i, s in enumerate(segs):
        s.save(os.path.join(OUT, 'seg_%02d.png' % i), optimize=True)
    if len(sys.argv) > 1:
        preview(sys.argv[1], img, segs)


if __name__ == '__main__':
    main()
