"""Removes the flat background from a drawing: cut_out.py in.png out.png pink|white [x,y ...]

The points name enclosed areas to remove too, where white clothes and eyes forbid guessing.

Finds background-coloured regions, then unmixes the anti-aliased rim so no halo of the old
background shows on a dark page. Needs OpenCV and NumPy; run by hand."""
import sys
import cv2
import numpy as np

source, target, kind = sys.argv[1:4]
seeds = [tuple(map(int, p.split(","))) for p in sys.argv[4:]]
image = cv2.imread(source, cv2.IMREAD_UNCHANGED)[:, :, :3].astype(np.float32)
b, g, r = image[:, :, 0], image[:, :, 1], image[:, :, 2]
if kind == "pink":
    flat = (r > 235) & (g > 185) & (r - g > 11) & (b - g > 4)
    smallest_hole = 14
else:
    flat = (np.minimum(np.minimum(r, g), b) > 236)
    smallest_hole = 10**9  # white clothes and eyes are not holes

count, labels, stats, _ = cv2.connectedComponentsWithStats(flat.astype(np.uint8), connectivity=4)
h, w = flat.shape
background = np.zeros((h, w), bool)
for i in range(1, count):
    x, y, cw, ch, area = stats[i]
    edge = x == 0 or y == 0 or x + cw == w or y + ch == h
    if (edge and area > 40) or area >= smallest_hole:
        background |= labels == i
        if not edge:
            print("removed", x, y, cw, ch, area)
    elif area > 60:
        print("kept", x, y, cw, ch, area)

for x, y in seeds:
    background |= labels == labels[y, x]
# Compression noise and stray sparkles are not part of the character.
_, parts, sizes, _ = cv2.connectedComponentsWithStats((~background).astype(np.uint8), connectivity=8)
background |= parts != 1 + int(np.argmax(sizes[1:, 4]))

# Within the rim, a pixel is background B showing through line colour F.
rim = cv2.dilate(background.astype(np.uint8), np.ones((3, 3), np.uint8), iterations=2).astype(bool) & ~background
known = background.astype(np.float32)
size = (15, 15)
weight = cv2.blur(known, size) + 1e-6
back = cv2.blur(image * known[:, :, None], size) / weight[:, :, None]
light = image.sum(axis=2)
light[background] = 1e6
alpha = np.where(background, 0.0, 1.0).astype(np.float32)
out = image.copy()
for y, x in zip(*np.nonzero(rim)):
    y0, y1, x0, x1 = max(0, y - 2), min(h, y + 3), max(0, x - 2), min(w, x + 3)
    window = light[y0:y1, x0:x1]
    k = np.unravel_index(np.argmin(window), window.shape)
    front = image[y0 + k[0], x0 + k[1]]
    axis = front - back[y, x]
    length = float(axis @ axis)
    if length < 900:
        continue
    a = float(np.clip((image[y, x] - back[y, x]) @ axis / length, 0, 1))
    alpha[y, x] = a
    out[y, x] = np.clip((image[y, x] - (1 - a) * back[y, x]) / max(a, 0.05), 0, 255) if a > 0.3 else front
result = np.dstack([out, alpha * 255]).round().astype(np.uint8)
result[alpha == 0] = 0
cv2.imwrite(target, result)
