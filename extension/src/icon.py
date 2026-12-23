# Draws the icons: python3 extension/src/icon.py (needs Pillow)
import os
from PIL import Image, ImageDraw
S = 1024; im = Image.new('RGBA', (S, S)); d = ImageDraw.Draw(im)
d.rounded_rectangle((32, 32, S - 32, S - 32), 220, fill=(22, 128, 60, 255))
d.polygon([(600, 140), (270, 560), (480, 560), (410, 884), (754, 440), (530, 440)], fill=(255, 255, 255, 255))
for n in (16, 32, 48, 128): im.resize((n, n), Image.LANCZOS).save(os.path.join(os.path.dirname(__file__), '..', 'icons', f'{n}.png'))
