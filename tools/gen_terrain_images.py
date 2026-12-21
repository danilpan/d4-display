#!/usr/bin/env python3
"""Собирает assets/terrain_images.bin - 5 картинок режимов Terrain Response
466x466, сырой RGB565 (little-endian, как буфер LVGL), подряд, без заголовка.
Порядок и размеры должны совпадать с main/terrain_view.c. Прозрачность
накладывается на чёрный (AMOLED: чёрный = пиксель выключен).

  pip install pillow
  python3 tools/gen_terrain_images.py [папка_с_png]

По умолчанию PNG берутся из ../design/terrain_response_466_pngs/ (в git не
входят). Файл прошивается в раздел `terrain` вместе с `idf.py flash`.
"""
import struct
import sys
from pathlib import Path
from PIL import Image

ORDER = ["01_general", "02_grass_gravel_snow", "03_mud_ruts", "04_sand", "05_rock_crawl"]
SIZE = 466

root = Path(__file__).resolve().parent.parent
src = Path(sys.argv[1]) if len(sys.argv) > 1 else root.parent / "design" / "terrain_response_466_pngs"
out = bytearray()
for name in ORDER:
    im = Image.open(src / f"{name}.png").convert("RGBA")
    if im.size != (SIZE, SIZE):
        sys.exit(f"{name}: размер {im.size}, нужен {SIZE}x{SIZE}")
    bg = Image.new("RGBA", im.size, (0, 0, 0, 255))
    px = Image.alpha_composite(bg, im).convert("RGB").tobytes()
    for i in range(0, len(px), 3):
        r, g, b = px[i], px[i + 1], px[i + 2]
        out += struct.pack("<H", ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3))
dst = root / "assets" / "terrain_images.bin"
dst.write_bytes(out)
print(f"{dst}: {len(out)} байт, {len(ORDER)} картинок")
