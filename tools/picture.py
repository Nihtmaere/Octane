"""Draws what the test run saw on screen: octane_test pictures, then python tools/picture.py OUT.png (needs Pillow)."""
import glob, os, sys
from PIL import Image, ImageDraw, ImageFont

W, H, CUT = 1920, 1080, 620
shots = []
for path in sorted(glob.glob('build/*.strokes')):
    image = Image.new('RGBA', (W, H), (70, 96, 110, 255))
    for line in open(path, encoding='utf-8'):
        kind, *v = line.rstrip('\n').split('\t')
        layer = Image.new('RGBA', (W, H))
        pen = ImageDraw.Draw(layer)
        if kind == 'R':
            x, y, w, h = map(float, v[:4])
            pen.rectangle((round(x * W), round(y * H), round((x + w) * W) - 1, max(round((y + h) * H) - 1, round(y * H))), '#' + v[4])
        elif kind == 'T':
            x, y, size = map(float, v[:3])
            font = ImageFont.truetype('seguisb.ttf', round(size * H))  # as ViceHook: Segoe UI Semibold, size x height
            pen.text((x * W, y * H), v[5], '#' + v[3], font, anchor=('la', 'ma', 'ra')[int(v[4])])
        else:
            x, y, w = map(float, v[:3])
            picture = Image.open('data/' + v[3].replace('\\', '/')).convert('RGBA')
            size = round(w * W), round(w * W * picture.height / picture.width)
            picture = picture.resize(size, Image.LANCZOS)
            picture.putalpha(picture.getchannel('A').point(lambda a, o=float(v[4]): round(a * o)))
            layer.paste(picture, (round(x * W), round(y * H)))
        image = Image.alpha_composite(image, layer)
    shots.append(image.crop((0, 0, CUT, 640)))
out = Image.new('RGB', (CUT * len(shots), 640))
for i, shot in enumerate(shots):
    out.paste(shot.convert('RGB'), (CUT * i, 0))
out.save(sys.argv[1])
