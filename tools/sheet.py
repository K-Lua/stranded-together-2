"""python tools/sheet.py <out.png> <picture>...   small copies side by side, three in a row"""
import sys
from PIL import Image, ImageDraw
out, names = sys.argv[1], sys.argv[2:]
w, h, n = 480, 270, min(3, len(names))
o = Image.new("RGB", (w * n, (h + 14) * ((len(names) + n - 1) // n)))
for i, f in enumerate(names):
    x, y = i % n * w, i // n * (h + 14)
    o.paste(Image.open(f).convert("RGB").resize((w, h)), (x, y + 14)); ImageDraw.Draw(o).text((x + 4, y + 1), f.split("/")[-1].split("\\")[-1], fill="white")
o.save(out)
