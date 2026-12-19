"""Draws the small button pictures of the menu's footer into data/Octane/icons (needs Pillow)."""
import math
import os
from PIL import Image, ImageDraw, ImageFont

OUT, S, BIG = 'data/Octane/icons', 64, 512  # drawn large, then made small: smooth edges
WHITE, DIM, DARK = (242, 246, 255, 255), (154, 163, 184, 255), (28, 30, 42, 255)
os.makedirs(OUT, exist_ok=True)


def icon(name, paint):
    image = Image.new('RGBA', (BIG, BIG))
    paint(ImageDraw.Draw(image))
    image.resize((S, S), Image.LANCZOS).save(f'{OUT}/{name}.png')


def button(pen):
    pen.ellipse((16, 16, 496, 496), DARK, DIM, 26)


def key(pen):
    pen.rounded_rectangle((16, 16, 496, 496), 96, DARK, DIM, 26)


def cross(pen):
    button(pen)
    for a, b in (((166, 166), (346, 346)), ((346, 166), (166, 346))):
        line(pen, (a, b), (124, 178, 232, 255), 40)


def circle(pen):
    button(pen)
    pen.ellipse((146, 146, 366, 366), None, (255, 102, 102, 255), 40)


def letter(text, color):
    def paint(pen):
        button(pen)
        pen.text((256, 262), text, color, ImageFont.truetype('segoeuib.ttf', 330), anchor='mm')
    return paint


def line(pen, points, color, width):
    pen.line(points, color, width, 'curve')
    for x, y in points:
        pen.ellipse((x - width / 2, y - width / 2, x + width / 2, y + width / 2), color)


def dpad(upright):
    def paint(pen):
        arms = ((176, 16, 336, 496), (16, 176, 496, 336))
        for box in arms:
            pen.rounded_rectangle(box, 44, DIM)
        for a, b, c, d in arms:
            pen.rounded_rectangle((a + 24, b + 24, c - 24, d - 24), 24, DARK)
        for near, far in ((52, 164), (348, 460)):  # the two arms meant, lit up
            pen.rounded_rectangle((212, near, 300, far) if upright else (near, 212, far, 300), 16, WHITE)
    return paint


def arrows(pen, upright, inner, outer, half):
    """Two arrow heads, `outer` from the edges."""
    for tip, base in ((outer, inner + 14), (BIG - outer, BIG - inner - 14)):
        shape = [(256, tip), (256 - half, base), (256 + half, base)]
        pen.polygon(shape if upright else [(y, x) for x, y in shape], WHITE)


def keys(upright):
    def paint(pen):
        key(pen)
        arrows(pen, upright, 210, 96, 92)
    return paint


def enter(pen):
    key(pen)
    line(pen, ((372, 150), (372, 290), (170, 290)), WHITE, 40)
    pen.polygon(((104, 290), (214, 206), (214, 374)), WHITE)


def star(pen):
    points = [(256 + r * math.sin(i * math.pi / 5), 274 - r * math.cos(i * math.pi / 5)) for i in range(10) for r in (236 if i % 2 == 0 else 100,)]
    pen.polygon(points, (25, 240, 255, 255))


def search(pen):
    pen.ellipse((70, 70, 330, 330), None, WHITE, 44)
    line(pen, ((300, 300), (440, 440)), WHITE, 56)


def back(pen):
    key(pen)
    line(pen, ((140, 256), (396, 256)), WHITE, 40)
    pen.polygon(((92, 256), (218, 160), (218, 352)), WHITE)


for name, paint in {
    'cross': cross, 'circle': circle, 'a': letter('A', (122, 214, 92, 255)), 'b': letter('B', (255, 102, 102, 255)),
    'pad_updown': dpad(True), 'pad_sides': dpad(False), 'key_updown': keys(True), 'key_sides': keys(False),
    'star': star, 'key_enter': enter, 'key_back': back, 'search': search,
}.items():
    icon(name, paint)
