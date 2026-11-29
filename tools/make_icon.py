"""Draw the SIDE-SHOW firmware tile (16:9, no text)."""
import math
import os

from PIL import Image, ImageDraw

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "firmware", "side-show", "icon.png")

W, H = 960, 540
img = Image.new("RGB", (W, H), (11, 13, 18))
d = ImageDraw.Draw(img)

# soft halo behind the motif
for r in range(300, 0, -12):
    a = int(18 * (1 - r / 300))
    d.ellipse((W // 2 - r, H // 2 - r, W // 2 + r, H // 2 + r),
              outline=(18 + a, 21 + a, 27 + a))

# eight channel bars, low to high, with copper caps
for i in range(8):
    x = 96 + i * 96
    h = 110 + i * 22
    d.rounded_rectangle((x, H - 90 - h, x + 58, H - 90), radius=9,
                        fill=(27, 31, 39), outline=(58, 64, 76), width=2)
    d.rectangle((x + 8, H - 100 - h, x + 50, H - 84 - h), fill=(232, 162, 60))

# one bright wave crossing the bars
wave = []
for x in range(60, W - 60, 3):
    y = H // 2 + int(62 * math.sin((x - 60) / 104.0) * (0.55 + 0.45 * math.sin(x / 330.0)))
    wave.append((x, y))
d.line(wave, fill=(255, 215, 154), width=7, joint="curve")
d.line([(x, y + 3) for x, y in wave], fill=(232, 162, 60), width=2, joint="curve")

# transport dots
for i in range(3):
    x = 180 + i * 40
    d.ellipse((x - 8, 74, x + 8, 90), fill=(87, 182, 163) if i < 2 else (232, 162, 60))

img.save(OUT, format="PNG", optimize=True)
print("wrote", OUT, os.path.getsize(OUT), "bytes")
