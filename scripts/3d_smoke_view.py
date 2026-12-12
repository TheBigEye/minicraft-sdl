"""Converts the smoke test's .rgb dumps into upscaled PNGs (needs Pillow).

The dumps are already RGB - three bytes per pixel, 288 x 176, the size of
the 3D viewport - so there is no palette to look up. They are upscaled by
exactly 3 with nearest neighbour sampling, which is how the game presents
them at normal window size.
"""
import sys
from PIL import Image

src = sys.argv[1] if len(sys.argv) > 1 else '/tmp/3d'

for name in ('surface', 'cave', 'sky'):
    path = '%s/%s.rgb' % (src, name)
    data = open(path, 'rb').read()

    im = Image.frombytes('RGB', (288, 176), data)
    im.resize((288 * 3, 176 * 3), Image.NEAREST).save('%s/%s.png' % (src, name))
    print('%s/%s.png' % (src, name))
