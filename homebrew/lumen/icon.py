#!/usr/bin/env python3
"""Original Lumen icon — dark glass + amber ring. No console marks."""
from PIL import Image, ImageDraw

W = 512
im = Image.new("RGB", (W, W), (8, 10, 16))
px = im.load()
for y in range(W):
    for x in range(W):
        t = y / (W - 1)
        s = x / (W - 1)
        r = int(10 + 18 * t + 10 * s)
        g = int(12 + 10 * t)
        b = int(18 + 22 * (1 - t) + 8 * s)
        px[x, y] = (r, g, b)

d = ImageDraw.Draw(im, "RGBA")
cx, cy = 256, 248
for i, col, a in (
    (210, (126, 200, 197), 28),
    (168, (232, 184, 109), 50),
    (128, (232, 184, 109), 90),
    (96, (242, 240, 234), 140),
):
    d.ellipse([cx - i, cy - i, cx + i, cy + i], outline=col + (a,), width=10)
d.ellipse([cx - 54, cy - 54, cx + 54, cy + 54], fill=(22, 26, 34, 230))
d.ellipse([cx - 22, cy - 22, cx + 22, cy + 22], fill=(232, 184, 109, 230))
d.rounded_rectangle([40, 430, 472, 456], radius=10, fill=(22, 26, 34, 210))
d.rounded_rectangle([48, 436, 200, 450], radius=6, fill=(232, 184, 109, 200))
im.save("sce_sys/icon0.png")
print("wrote sce_sys/icon0.png")
