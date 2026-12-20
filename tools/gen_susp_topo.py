#!/usr/bin/env python3
"""Генерирует main/susp_topo.c (фоновые топо-линии экрана подвески) из SVG-референса.
Использование: tools/gen_susp_topo.py d4_suspension_466.svg > main/susp_topo.c"""
import re, sys
s = open(sys.argv[1]).read()
t = s[s.find('id="topo_lines"'):s.find('</g>', s.find('id="topo_lines"'))]
paths = re.findall(r' d="([^"]+)"', t)
out = ['// СГЕНЕРИРОВАНО tools/gen_susp_topo.py из d4_suspension_466.svg - не править руками.',
       '#include "susp_topo.h"', '']
for i, p in enumerate(paths):
    pts = [(round(float(x)), round(float(y))) for x, y in re.findall(r'[ML]\s*([\d.\-]+)\s+([\d.\-]+)', p)]
    out.append(f'static const lv_point_precise_t topo_{i}[] = {{' + ','.join(f'{{{x},{y}}}' for x, y in pts) + '};')
out.append('\nconst susp_topo_line_t susp_topo_lines[] = {')
for i, p in enumerate(paths):
    n = len(re.findall(r'[ML]\s*[\d.\-]+\s+[\d.\-]+', p))
    out.append(f'    {{topo_{i}, {n}}},')
out.append('};')
out.append(f'const int susp_topo_line_count = {len(paths)};')
print('\n'.join(out))
