#!/usr/bin/env python3
"""Draws the HOME Menu banner and its short sound. Needs: pip install cairosvg pillow freetype-py"""
import io, math, os, re, struct, wave, cairosvg
from PIL import Image, ImageDraw, ImageFont
R = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')
S = 4; W, H = 256 * S, 128 * S
im = Image.new('RGBA', (W, H), (0, 0, 0, 0)); d = ImageDraw.Draw(im)
d.rounded_rectangle((6 * S, 10 * S, 250 * S, 118 * S), 22 * S, fill=(247, 245, 240, 255))
logo = Image.open(io.BytesIO(cairosvg.svg2png(url=os.path.join(R, 'assets', 'logo.svg'), output_width=66 * S, output_height=66 * S)))
f = ImageFont.truetype(os.path.join(R, 'tools', 'fonts', 'source-serif-4-600.ttf'), 40 * S)
tw = d.textlength('ClauDS', font=f); x = (W - 66 * S - 14 * S - tw) / 2
im.alpha_composite(logo, (int(x), 31 * S)); d.text((x + 80 * S, 64 * S), 'ClauDS', font=f, fill=(26, 26, 26, 255), anchor='lm')
im.resize((256, 128), Image.LANCZOS).save(os.path.join(R, '3ds', 'banner.png'))
rate, out = 22050, []
for i in range(int(rate * 1.6)): # two soft notes
    t = i / rate; v = 0
    for start, hz in ((0, 523.25), (.16, 783.99)):
        if t > start: u = t - start; v += math.sin(2 * math.pi * hz * u) * min(1, u * 60) * math.exp(-u * 3.2) + .25 * math.sin(4 * math.pi * hz * u) * min(1, u * 60) * math.exp(-u * 6)
    out.append(int(v * 6500 * min(1, (1.6 - t) * 12)))
with wave.open(os.path.join(R, '3ds', 'banner.wav'), 'wb') as w:
    w.setnchannels(2); w.setsampwidth(2); w.setframerate(rate); w.writeframes(b''.join(struct.pack('<hh', v, v) for v in out))
