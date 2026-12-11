# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
# generate the shared 64-color Sport ring frames
import io
import math
from functools import lru_cache

from PIL import Image, ImageDraw

SIZE = 316
CENTER = SIZE // 2
SCALE = 2
START = 150
SWEEP = 240


def ramp(stops, count):
    result = []
    for i in range(count):
        result.append(mix(stops, i / (count - 1)))
    return result


def mix(stops, fraction):
    pos = max(0, min(1, fraction)) * (len(stops) - 1)
    j = min(int(pos), len(stops) - 2)
    return tuple(round(a + (b - a) * (pos-j)) for a, b in zip(stops[j], stops[j+1]))


REDS = [(26,4,7),(82,5,11),(150,12,17),(211,28,26),(247,64,43)]
FIRE = [(91,14,9),(175,37,8),(234,68,13),(255,122,23),(255,176,55),(255,226,147),(255,250,222)]
METAL = [(8,10,12),(37,42,44),(81,88,87),(131,140,134),(176,182,169),(221,225,209)]
# palette index 0 is reserved for transparent pixels
PALETTE = [(0,0,0)] + ramp(REDS,20) + ramp(FIRE,22) + ramp(METAL,18) + [(245,247,234),(255,252,238),(255,255,255)]
assert len(PALETTE) == 64
RGB = bytes(v for color in PALETTE for v in color)
TEMPLATE = Image.new("P",(1,1))
TEMPLATE.putpalette(RGB)


@lru_cache(maxsize=1)
def skins():
    side = SIZE*SCALE
    dark, lit = Image.new("RGBA",(side,side)), Image.new("RGBA",(side,side))
    pixels, active = dark.load(), lit.load()
    red, fire, steel = PALETTE[1:21], PALETTE[21:43], PALETTE[43:61]
    bayer = ((0,8,2,10),(12,4,14,6),(3,11,1,9),(15,7,13,5))
    def sample(table, value):
        pos = max(0,min(1,value))*(len(table)-1)
        return table[min(len(table)-1,int(pos+dither))]
    for y in range(side):
        for x in range(side):
            dx, dy = (x+.5)/SCALE-CENTER, (y+.5)/SCALE-CENTER
            rad = math.hypot(dx,dy)
            if not 105 <= rad <= 149:
                continue
            dither = (bayer[(y//SCALE)%4][(x//SCALE)%4]+.5)/16
            deg = math.degrees(math.atan2(dy,dx)) % 360
            travel = (deg-START) % 360
            if travel > SWEEP:
                continue
            top = (0.5+0.5*math.cos(math.radians(deg-258)))**3
            if rad >= 144:
                bevel = (rad-144)/5
                stripe = max(0, 1-abs(bevel-.55)*2.1)
                base = hot = sample(steel,.04+stripe*(.32+.67*top))
            else:
                u = (rad-105)/39
                crown = math.sin(math.pi*u)**.7
                cut = min(travel%15,15-travel%15)
                depth = min(1, max(.10,(cut-.12)/.77))
                if u > .91:
                    depth *= .47
                base = sample(red, (.18+.43*crown+.27*top+.07*u)*depth)
                hot = sample(fire,(.15+.62*crown+.17*u+.08*top)*depth)
            pixels[x,y], active[x,y] = (*base,255), (*hot,255)
    return dark,lit


def polar(degrees,radius):
    angle = math.radians(degrees)
    return tuple(round(SCALE*(CENTER+radius*t)) for t in (math.cos(angle),math.sin(angle)))


def draw_frame(step):
    base, hot = skins()
    frame = base.copy()
    angle = START + SWEEP*step/40
    if step:
        mask = Image.new("L",frame.size)
        ImageDraw.Draw(mask).pieslice((0,0,frame.width,frame.height),START,angle,fill=255)
        frame.paste(hot,(0,0),mask)
    brush = ImageDraw.Draw(frame)
    for spread, outer, inner, color in [(3.3,154,100,(194,47,19)), (2,153,100,(255,150,36)),
            (1,152,99,(255,246,202))]:
        brush.polygon([polar(angle-spread,outer-3),polar(angle,outer),polar(angle+spread,outer-3),
                       polar(angle+.30,inner),polar(angle-.30,inner)],fill=color)
    rgba = frame.resize((SIZE,SIZE),Image.Resampling.LANCZOS)
    compact = rgba.convert("RGB").quantize(palette=TEMPLATE,dither=Image.Dither.NONE)
    lookup = bytes([43]+list(range(1,64))+[43]*192)
    indexed = Image.frombytes("P",rgba.size,compact.tobytes().translate(lookup))
    indexed.putpalette(RGB)
    indexed.paste(0,mask=rgba.getchannel("A").point(lambda a: 255 if a < 100 else 0))
    blob = io.BytesIO()
    indexed.save(blob,"PNG",transparency=0,optimize=True)
    return blob.getvalue()
