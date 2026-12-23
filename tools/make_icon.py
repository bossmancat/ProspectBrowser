"""Draws resources/prospect.ico from the art in resources/art. Needs Pillow; run by hand."""
import os
from PIL import Image, ImageDraw

RES = os.path.join(os.path.dirname(__file__), "..", "resources")
S = 1024
mask = Image.new("L", (S, S))
ImageDraw.Draw(mask).rounded_rectangle((24, 24, S - 24, S - 24), 250, fill=255)
tile = Image.new("RGBA", (S, S), (255, 157, 192, 255))
draw = ImageDraw.Draw(tile)
for row in range(9):  # the polka dots of the original picture
    for column in range(9):
        x, y = column * 128 + (row % 2) * 64, row * 128
        draw.ellipse((x - 26, y - 26, x + 26, y + 26), fill=(255, 184, 210, 255))
cat = Image.open(os.path.join(RES, "art", "cat.webp")).convert("RGBA").crop((44, 0, 344, 300))
cat = cat.resize((940, 940), Image.LANCZOS)
tile.alpha_composite(cat, (42, 84))
icon = Image.new("RGBA", (S, S))
icon.paste(tile, (0, 0), mask)
sizes = [16, 20, 24, 32, 40, 48, 64, 128, 256]
icon.save(os.path.join(RES, "prospect.ico"), sizes=[(s, s) for s in sizes], bitmap_format="png")
