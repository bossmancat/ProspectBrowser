"""Draws resources/prospect.ico: dark rock with one vein of gold. Needs Pillow; run by hand."""
import os
from PIL import Image, ImageDraw

S = 1024
img = Image.new("RGBA", (S, S))
d = ImageDraw.Draw(img)
d.rounded_rectangle((32, 32, S - 32, S - 32), 212, fill=(0x1E, 0x21, 0x25), outline=(0x3A, 0x3F, 0x46), width=16)
# Two darker facets give the rock an edge at large sizes and vanish at small ones.
d.polygon([(44, 620), (300, 470), (470, 980), (240, 980), (110, 930), (44, 800)], fill=(0x16, 0x18, 0x1B))
d.polygon([(980, 330), (700, 520), (760, 980), (840, 960), (950, 860), (980, 760)], fill=(0x16, 0x18, 0x1B))
gold = (0xD9, 0xA4, 0x41)
d.polygon([(706, 32), (560, 340), (668, 452), (392, 700), (470, 800), (300, 992),
           (452, 992), (640, 790), (548, 700), (842, 440), (716, 318), (842, 32)], fill=gold)
mask = Image.new("L", (S, S))
ImageDraw.Draw(mask).rounded_rectangle((32, 32, S - 32, S - 32), 212, fill=255)
img.putalpha(mask)
out = os.path.join(os.path.dirname(__file__), "..", "resources")
sizes = [16, 20, 24, 32, 40, 48, 64, 128, 256]
img.save(os.path.join(out, "prospect.ico"), sizes=[(s, s) for s in sizes], bitmap_format="png")
