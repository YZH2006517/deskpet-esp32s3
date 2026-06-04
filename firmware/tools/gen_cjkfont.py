# -*- coding: utf-8 -*-
"""生成 16x16 中文点阵字库 assets/cjkfont.bin (U+3000..U+9FFF, 每字32字节)。
开发用工具——普通使用者不需要运行(仓库已带好 cjkfont.bin)。
用法: python gen_cjkfont.py [字体文件路径]
默认用系统黑体; 输出到 ../assets/cjkfont.bin (相对本脚本)。
"""
import os
import sys
from PIL import Image, ImageFont, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
FONT = sys.argv[1] if len(sys.argv) > 1 else "C:/Windows/Fonts/simhei.ttf"
LO, HI = 0x3000, 0x9FFF
SIZE = 16
OUT = os.path.join(HERE, "..", "assets", "cjkfont.bin")

font = ImageFont.truetype(FONT, SIZE)
img = Image.new("L", (SIZE, SIZE), 0)
draw = ImageDraw.Draw(img)

buf = bytearray()
for i in range(HI - LO + 1):
    draw.rectangle([0, 0, SIZE, SIZE], fill=0)
    ch = chr(LO + i)
    try:
        bbox = draw.textbbox((0, 0), ch, font=font)
        x = (SIZE - (bbox[2] - bbox[0])) // 2 - bbox[0]
        y = (SIZE - (bbox[3] - bbox[1])) // 2 - bbox[1]
        draw.text((x, y), ch, fill=255, font=font)
    except Exception:
        pass
    px = img.load()
    for row in range(SIZE):
        b0 = b1 = 0
        for col in range(SIZE):
            if px[col, row] > 110:
                if col < 8:
                    b0 |= (0x80 >> col)
                else:
                    b1 |= (0x80 >> (col - 8))
        buf.append(b0)
        buf.append(b1)

os.makedirs(os.path.dirname(OUT), exist_ok=True)
with open(OUT, "wb") as f:
    f.write(buf)
print("wrote", os.path.abspath(OUT), len(buf), "bytes")
