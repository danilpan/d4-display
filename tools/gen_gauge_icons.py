#!/usr/bin/env python3
"""Вырезает иконки температурных экранов из PNG-макетов владельца (466x466) в
маски A8 для LVGL -> main/gauge_icons.c. Иконка рисуется на экране
перекрашиванием маски, поэтому берётся только яркость (светло-сиреневый на тёмном).

  python3 tools/gen_gauge_icons.py            # макеты берутся из ../design/gauge_icons_src/
Нужен Pillow."""
import os, sys
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.join(HERE, '..', '..', 'design', 'gauge_icons_src')
OUT = os.path.join(HERE, '..', 'main', 'gauge_icons.c')
ICONS = [('coolant', 'd4_temp_engine_466.png'),
         ('trans', 'd4_temp_trans_466.png'),
         ('compressor', 'd4_temp_compressor_466.png')]
REGION = (185, 112, 282, 196)   # где лежит иконка на макете
BG_R, ICON_R, FLOOR = 0x15, 0xBD, 70   # топо-линии (R~44) отсекаются порогом

def mask(path):
    im = Image.open(path).convert('RGB').crop(REGION)
    w, h = im.size
    a = [[0] * w for _ in range(h)]
    for y in range(h):
        for x in range(w):
            r = im.getpixel((x, y))[0]
            a[y][x] = 0 if r <= FLOOR else min(255, int((r - FLOOR) * 255 / (ICON_R - FLOOR)))
    ys = [y for y in range(h) if any(a[y])]
    xs = [x for x in range(w) if any(a[y][x] for y in range(h))]
    x0, x1, y0, y1 = min(xs), max(xs) + 1, min(ys), max(ys) + 1
    return [row[x0:x1] for row in a[y0:y1]], (REGION[0] + x0, REGION[1] + y0)

lines = ['// Сгенерировано tools/gen_gauge_icons.py из макетов владельца - не править руками.',
         '#include "gauge_icons.h"', '']
for name, f in ICONS:
    rows, (ox, oy) = mask(os.path.join(SRC, f))
    h, w = len(rows), len(rows[0])
    print(f'{name}: {w}x{h} at ({ox},{oy}) centre=({ox + w / 2:.1f},{oy + h / 2:.1f})')
    data = ','.join(str(v) for row in rows for v in row)
    lines += [f'static const uint8_t k_{name}[{w * h}] = {{{data}}};',
              f'static const lv_image_dsc_t d_{name} = {{',
              f'    .header = {{.magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_A8, .w = {w}, .h = {h}, .stride = {w}}},',
              f'    .data_size = {w * h}, .data = k_{name}}};',
              f'const gauge_icon_t gauge_icon_{name} = {{&d_{name}, {ox}, {oy}}};', '']
open(OUT, 'w').write('\n'.join(lines))
