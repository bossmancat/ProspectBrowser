"""Turns the two cut-outs into the UI art: make_art.py helmet.png cat.png

Each figure gets a pale sticker outline, because black hair disappears on a dark page, and is
cropped so its lower edge can sit on a border. Needs OpenCV, NumPy and Pillow; run by hand."""
import os
import sys
import cv2
import numpy as np
from PIL import Image, ImageDraw

OUT = os.path.join(os.path.dirname(__file__), "..", "resources", "art")
LINE = (255, 214, 228)


def sticker(path, width):
    art = Image.open(path).convert("RGBA")
    padded = Image.new("RGBA", (art.width + 40, art.height + 40))
    padded.paste(art, (20, 20))
    solid = (np.array(padded)[:, :, 3] > 100).astype(np.uint8)
    distance = cv2.distanceTransform(1 - solid, cv2.DIST_L2, 5)
    alpha = np.clip(width + 0.5 - distance, 0, 1)
    alpha = cv2.GaussianBlur(alpha.astype(np.float32), (3, 3), 0)
    line = np.zeros((*alpha.shape, 4), np.uint8)
    line[:, :, :3] = LINE
    line[:, :, 3] = (alpha * 255).round()
    return Image.alpha_composite(Image.fromarray(line), padded)


def save(image, name, height):
    size = (round(image.width * height / image.height), height)
    image.resize(size, Image.LANCZOS).save(os.path.join(OUT, name), quality=90, method=6)
    print(name, size, os.path.getsize(os.path.join(OUT, name)))


def close_helmet(path):
    """The original picture ends just below the top of the helmet; continue its curve."""
    art = Image.open(path).convert("RGBA")
    row = np.array(art)[2]
    solid = np.nonzero(row[:, 3] > 200)[0]
    left, right = int(solid[0]), int(solid[-1])
    rise = 20
    half = (right - left) / 2
    radius = (half * half + rise * rise) / (2 * rise)
    fill = tuple(int(v) for v in np.median(row[left + 20:right - 20, :3], axis=0)) + (255,)
    scale = 4
    top = Image.new("RGBA", (art.width * scale, (rise + 4) * scale))
    draw = ImageDraw.Draw(top)
    cx, cy = (left + half) * scale, (radius + 4) * scale
    for r, color in ((radius, (38, 33, 36, 255)), (radius - 3.5, fill)):
        draw.ellipse((cx - r * scale, cy - r * scale, cx + r * scale, cy + r * scale), fill=color)
    top = top.resize((art.width, rise + 4), Image.LANCZOS)
    out = Image.new("RGBA", (art.width, art.height + rise + 4))
    out.paste(top, (0, 0))
    out.paste(art, (0, rise + 4))
    closed = path.replace(".png", "-closed.png")
    out.save(closed)
    return closed


helmet = sticker(close_helmet(sys.argv[1]), 5)
cat = sticker(sys.argv[2], 5)
save(helmet.crop((14, 10, 640, 470)), "helmet.webp", 460)
save(cat.crop((104, 34, 456, 500)), "cat.webp", 466)
save(helmet.crop((50, 10, 560, 470)), "helmet-small.webp", 128)
save(cat.crop((180, 34, 440, 334)), "cat-small.webp", 128)
