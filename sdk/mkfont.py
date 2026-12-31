#!/usr/bin/env python3
"""mkfont.py FONT.ttf OUT.h : the letters of the SDK as a table, 4 bits of coverage for each point. Barlow is free under the OFL."""
import sys
from PIL import Image, ImageDraw, ImageFont
S = 40; f = ImageFont.truetype(sys.argv[1], S); chars = [chr(c) for c in range(32, 127)] + list('çğıöşüÇĞİÖŞÜâîû×÷°−…€₺√π²³•')
asc, desc = f.getmetrics(); H = asc + desc; out = []; idx = []
for c in chars:
    if f.getmask(c).getbbox() is None and c != ' ': continue
    adv = f.getlength(c); W = max(1, int(adv + .999) + 4); im = Image.new('L', (W, H)); ImageDraw.Draw(im).text((2, 0), c, 255, font=f); b = im.tobytes(); idx.append((ord(c), len(out), W, round(adv * 16)))
    for y in range(H):
        for x in range(0, W, 2): out.append((b[y * W + x] >> 4) | ((b[y * W + x + 1] >> 4) << 4 if x + 1 < W else 0))
with open(sys.argv[2], 'w') as o:
    o.write(f'/* Made by mkfont.py from Barlow Semi Condensed Medium (SIL Open Font License 1.1). */\nenum {{ KXF_SIZE = {S}, KXF_H = {H}, KXF_ASC = {asc}, KXF_N = {len(idx)} }};\nstatic const struct {{ unsigned short c; unsigned at; unsigned char w; unsigned short adv; }} kxf_i[] = {{ ' + ', '.join('{ %d, %d, %d, %d }' % t for t in idx) + ' };\nstatic const unsigned char kxf_d[] = {\n' + ',\n'.join(','.join(map(str, out[i:i + 64])) for i in range(0, len(out), 64)) + ' };\n')
