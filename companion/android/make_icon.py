# The launcher icon: BOOMER's first frame (app/art/boomer.png, a strip of 32x32 frames) on the app's dark ground,
# pixel-doubled to every density.  python3 make_icon.py
import os
from PIL import Image
here = os.path.dirname(os.path.abspath(__file__))
strip = Image.open(os.path.join(here, '..', '..', 'app', 'art', 'boomer.png')).convert('RGBA')
f = strip.crop((0, 0, 32, 32))
for d, px in (('mdpi', 48), ('hdpi', 72), ('xhdpi', 96), ('xxhdpi', 144), ('xxxhdpi', 192)):
    im = Image.new('RGBA', (px, px), (26, 24, 30, 255))
    k = px * 3 // 4 // 32 or 1
    s = f.resize((32 * k, 32 * k), Image.NEAREST)
    im.alpha_composite(s, ((px - s.width) // 2, (px - s.height) // 2))
    out = os.path.join(here, 'res', 'mipmap-' + d); os.makedirs(out, exist_ok=True)
    im.save(os.path.join(out, 'ic_launcher.png'))
print('icons ok')
