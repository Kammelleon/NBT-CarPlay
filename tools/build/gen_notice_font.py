#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# generate coverage bitmaps for the decoder's stability notice

# Copyright (C) 2026 Valentin Radu

import struct
import sys
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parents[2]
font_path = sys.argv[1] if len(sys.argv) > 1 else "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf"
size = int(sys.argv[2]) if len(sys.argv) > 2 else 32
font = ImageFont.truetype(font_path, size)
ascent, descent = font.getmetrics()
height = ascent + descent
chars = [chr(c) for c in range(32, 127)]

glyphs, data = [], bytearray()
for ch in chars:
    left, _, right, _ = font.getbbox(ch, anchor="ls")
    left = min(left, 0)
    width = max(right - left, 0)
    advance = round(font.getlength(ch))
    if width:
        img = Image.new("L", (width, height), 0)
        ImageDraw.Draw(img).text((-left, ascent), ch, font=font, fill=255, anchor="ls")
        bits = img.tobytes()
    else:
        bits = b""
    glyphs.append((advance, left, width, len(data)))
    data += bits

out = bytearray(b"NBTF") + bytes([1, height, ascent, len(chars)])
for advance, left, width, offset in glyphs:
    out += struct.pack("<bbBBI", advance, left, width, 0, offset)
out += struct.pack("<I", len(data)) + data
(ROOT / "apps/decoder/nbt_notice.font").write_bytes(bytes(out))
print("%d glyphs, %d bytes, height %d" % (len(chars), len(data), height))
