"""Build the plugin's title logo (Resources/Logo Title.png) from the README logo.

docs/images/logo.png is black outlines on a red block, 697x87, with "beatz" and a (c)
that are unreadable at plugin size. This keeps MONOLIT only, turns the outlines into
red (#FF0044) on a transparent background, and thickens them so they stay about 2 px
wide where the editor draws the logo (~195 px wide at 100% scale).

A stopgap until there is a vector original: replace the output with an export of
that when it exists. The crop coordinates are specific to docs/images/logo.png.

Usage: python scripts/make_logo.py [src] [dst] [added stroke px] [width]
"""
import sys
from PIL import Image, ImageDraw, ImageFilter

src = sys.argv[1] if len(sys.argv) > 1 else "docs/images/logo.png"
dst = sys.argv[2] if len(sys.argv) > 2 else "Resources/Logo Title.png"
add = int(sys.argv[3]) if len(sys.argv) > 3 else 4
out_w = int(sys.argv[4]) if len(sys.argv) > 4 else 1600
RED = (255, 0, 68)
UP = 4   # work at 4x so thresholding and thickening keep clean edges

im = Image.open(src).convert("RGB")
ink = im.getchannel("R").point(lambda r: 255 - r)        # black outlines -> alpha
ImageDraw.Draw(ink).rectangle((622, 55, im.width, im.height), fill=0)  # "beatz"
ink = ink.crop((4, 5, 657, 82))                            # drops the (c)

big = ink.resize((ink.width * UP, ink.height * UP), Image.LANCZOS)
big = big.point(lambda a: 255 if a >= 128 else 0)
if add > 0:
    big = big.filter(ImageFilter.MaxFilter(add * UP + 1))
alpha = big.resize((out_w, round(big.height * out_w / big.width)), Image.LANCZOS)

out = Image.new("RGBA", alpha.size, RED + (0,))
out.putalpha(alpha)
out.save(dst)
print(dst, out.size)
