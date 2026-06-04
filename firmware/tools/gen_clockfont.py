# -*- coding: utf-8 -*-
"""生成时钟用大数字字库 main/clockfont.h: 字符 0-9 和 : , 46x84 像素 1bpp。
开发用工具——普通使用者不需要运行(仓库已带好 clockfont.h)。
用法: python gen_clockfont.py [字体文件路径]
输出到 ../main/clockfont.h (相对本脚本)。
"""
import os
import sys
from PIL import Image, ImageFont, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
FONT = sys.argv[1] if len(sys.argv) > 1 else "C:/Windows/Fonts/simhei.ttf"
W, H = 46, 84
SIZE = 80
CHARS = "0123456789:"
OUT = os.path.join(HERE, "..", "main", "clockfont.h")

font = ImageFont.truetype(FONT, SIZE)
img = Image.new("L", (W, H), 0)
draw = ImageDraw.Draw(img)
bpr = (W + 7) // 8

lines = []
lines.append("/* 自动生成: 时钟大数字 0-9 与冒号, %dx%d 1bpp */" % (W, H))
lines.append("#ifndef __CLOCKFONT_H__\n#define __CLOCKFONT_H__\n#include <stdint.h>")
lines.append("#define CF_W %d\n#define CF_H %d\n#define CF_BPR %d" % (W, H, bpr))
lines.append("static const uint8_t CLOCKFONT[%d][%d] = {" % (len(CHARS), bpr * H))

for ch in CHARS:
    draw.rectangle([0, 0, W, H], fill=0)
    bbox = draw.textbbox((0, 0), ch, font=font)
    x = (W - (bbox[2] - bbox[0])) // 2 - bbox[0]
    y = (H - (bbox[3] - bbox[1])) // 2 - bbox[1]
    draw.text((x, y), ch, fill=255, font=font)
    px = img.load()
    row_bytes = []
    for r in range(H):
        for b in range(bpr):
            v = 0
            for bit in range(8):
                col = b * 8 + bit
                if col < W and px[col, r] > 110:
                    v |= (0x80 >> bit)
            row_bytes.append(v)
    lines.append("  {" + ",".join(str(v) for v in row_bytes) + "}, /* '%s' */" % ch)

lines.append("};")
lines.append("#endif")

with open(OUT, "w", encoding="utf-8") as f:
    f.write("\n".join(lines))
print("wrote", os.path.abspath(OUT), len(CHARS), "glyphs")
