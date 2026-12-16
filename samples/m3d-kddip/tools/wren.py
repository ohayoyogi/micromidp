#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Generate two original resources; no DCC package, SDK, or input assets required."""
import argparse
from pathlib import Path
from struct import pack

ROOT = Path(__file__).resolve().parent.parent
COLORS = [
    0x111D34, 0x203653, 0x35516B, 0x53738D,  # dark metal
    0x7396AB, 0xADCCD0, 0xDCF3E6, 0xFFF4D7,  # ceramic
    0xB14232, 0xF2623F, 0xFF9E49, 0xFFDF7E,  # paint
    0x126578, 0x1FB6B4, 0x6EFFE2, 0xFAFEFF,  # lights
]
segments = []
faces = []


def bone(name, parent, position):
    segments.append((name, parent, position, []))
    return len(segments) - 1


def vertex(p):
    points = segments[-1][3]
    if p not in points:
        points.append(p)
    return sum(len(s[3]) for s in segments[:-1]) + points.index(p)


def face(color, *points):
    ids = [vertex(p) for p in points]
    for i in range(2, len(ids)):
        faces.append((ids[0], ids[i-1], ids[i], color))


def panel(outline, front, back, lit, shade, rim):
    """Extrude an XY perimeter with a darker, beveled rim."""
    near = [(x, y, front) for x, y in outline]
    far = [(x, y, back) for x, y in outline]
    face(lit, *near)
    face(shade, *reversed(far))
    for a in range(len(outline)):
        b = a-1
        face(rim, near[b], near[a], far[a], far[b])


def shell(rings, colors):
    """Stack octagonal sections (y, x radius, z radius, z center)."""
    previous = None
    for k, (y, w, h, z) in enumerate(rings):
        ring = [(x, y, z+dz) for x, dz in (
            (-w//2, -h), (w//2, -h), (w, -h//2), (w, h//2),
            (w//2, h), (-w//2, h), (-w, h//2), (-w, -h//2))]
        if previous is None:
            face(colors[0], *ring)
        else:
            for j in range(8):
                light = (0, 0, 1, 1, 2, 2, 1, 1)[j]
                face(max(0, colors[k]-light), previous[j-1], previous[j], ring[j], ring[j-1])
        previous = ring
    face(colors[-1], *reversed(previous))


def build():
    body = bone('body', -1, (0, 0, 0))
    shell([(-12, 17, 16, 2), (1, 28, 23, 2), (23, 24, 21, 6),
           (38, 14, 14, 11)], [5, 5, 3, 1])
    # Keel, breast plates, and a tiny status lamp.
    panel([(-18, 2), (18, 2), (11, 24), (0, 31), (-11, 24)], -21, -14, 6, 4, 5)
    face(5, (0, 3, -22), (15, 4, -22), (9, 22, -22), (0, 28, -22))
    panel([(-10, 6), (10, 6), (6, 14), (-6, 14)], -23, -21, 1, 0, 3)
    face(14, (-5, 8, -24), (5, 8, -24), (3, 11, -24), (-3, 11, -24))
    for side in (-1, 1):
        panel([(side*x, y) for x, y in [(5, 30), (14, 28), (17, 42), (7, 42)]],
              -3, 7, 2, 0, 1)
        panel([(side*x, y) for x, y in [(7, 40), (17, 39), (21, 46), (5, 47)]],
              -12, 5, 10, 8, 9)
    # Tail stack behind the wings.
    for side in (-1, 1):
        a, b, c = (side*3, 15, 13), (side*17, 22, 13), (side*30, 52, 48)
        face(2, a, b, c)
        face(4, a, c, (side*7, 43, 46))

    bone('head', body, (0, -16, -4))
    shell([(-34, 14, 14, 0), (-26, 27, 23, -3), (-14, 33, 27, -3),
           (4, 31, 26, -2), (15, 22, 20, 0)], [7, 7, 6, 6, 5])
    # Crown beacon.
    panel([(-14, -29), (-4, -45), (9, -48), (5, -32)], -6, 5, 10, 8, 9)
    face(11, (-13, -30, -7), (-4, -45, -7), (8, -48, -7), (-3, -36, -7))
    panel([(-29, -11), (-21, -20), (21, -20), (29, -11), (26, 1),
           (12, 8), (-12, 8), (-26, 1)], -32, -17, 0, 2, 3)
    for s in (-1, 1):
        def mask(points, depth):
            return [(s*x, y, depth) for x, y in points]
        face(1, *mask([(1, -18), (20, -18), (26, -10), (25, -5)], -33))
        face(12, *mask([(5, -6), (8, -14), (19, -15), (22, -9),
                        (19, 0), (8, 0)], -34))
        face(14, *mask([(8, -8), (11, -12), (17, -12), (19, -8),
                        (17, -2), (10, -2)], -35))
        face(15, *mask([(10, -10), (14, -11), (13, -7), (10, -7)], -36))
        panel([(s*x, y) for x, y in [(27, -12), (35, -12), (36, 0), (27, 3)]],
              -13, 9, 10, 8, 9)
        face(8, *mask([(30, -9), (34, -9), (33, -3), (30, -3)], -14))
    tip = (0, 9, -47)
    face(11, (-9, 3, -33), (0, 0, -34), tip)
    face(10, (0, 0, -34), (9, 3, -33), tip)
    face(8, (-9, 3, -33), tip, (9, 3, -33), (0, 13, -27))

    for s, tag in [(-1, 'l'), (1, 'r')]:
        arm = bone(tag+'-arm', body, (22*s, 1, 3))
        panel([(s*x, y) for x, y in [(-3,-8), (15,-16), (39,-13),
              (41, 2), (18, 14), (0, 9)]], -7, 11, 5, 3, 4)
        face(7, (s*-3, -8, -8), (s*15, -16, -8), (s*39, -13, -8), (s*12, 3, -8))
        face(3, (s*12, 3, -8), (s*39, -13, -8), (s*35, 4, -8), (s*18, 13, -8))
        panel([(s*x, y) for x, y in [(25,-11), (37,-10), (36, 2), (25, 5)]],
              -10, -8, 2, 0, 1)
        face(14, (s*29, -7, -11), (s*35, -7, -11), (s*33, -1, -11), (s*29, 0, -11))
        bone(tag+'-tip', arm, (36*s, -4, 0))
        for i in (2, 1, 0):
            x, y, z = 53-8*i, -27+25*i, -4+i*5
            panel([(s*dx, dy) for dx, dy in [(-4,-6+i*5),
                  (x,y), (x-6,y+12), (11,10+6*i), (0,7+4*i)]],
                  z, z+5, [7,5,3][i], 2, 4)
            face([10, 9, 13][i], (s*x, y, z-1), (s*(x-6), y+12, z-1),
                 (s*(x-16), y+11, z-1), (s*(x-12), y+4, z-1))


def bits(fields):
    """Pack little-endian bit fields, starting at the lowest bit."""
    value = 0
    shift = 0
    out = bytearray()
    for width, number in fields:
        value |= (number & ((1 << width)-1)) << shift
        shift += width
        while shift >= 8:
            out.append(value & 255)
            shift -= 8
            value >>= 8
    if shift:
        out.append(value)
    return out


# User-defined opaque trailer. Not an SDK ID or an authenticity claim.
TAG = b'WREN:OPEN-ASSET:0001'
assert len(TAG) == 20


def model():
    vertices = [p for _, _, _, points in segments for p in points]
    out = bytearray(pack('<2sH4B11H', b'MB', 5, 2, 0, 3, 1,
                         len(vertices), 0, 0, len(segments),
                         len(faces), 0, 1, 1, len(COLORS), len(faces), 0))
    # Native loader requires one texture slot even for an untextured figure.
    out += pack('<2H', 0, 0)  # Empty texture-triangle and texture-quad counts.
    for i in range(0, len(vertices), 64):
        batch = vertices[i:i+64]
        out.append(len(batch)-1)  # 8-bit signed coordinates
        for p in batch:
            out += pack('<bbb', *p)
    width = (len(vertices)-1).bit_length()
    out += bytes([4, width, 8, 4, 0])
    for rgb in COLORS:
        out += rgb.to_bytes(3, 'big')
    out += bits(pair for a,b,c,color in faces for pair in
                ((4,8), (width,a), (width,b), (width,c), (4,color)))
    for _, parent, (x,y,z), points in segments:
        out += pack('<Hh12h', len(points), parent, 4096,0,0,x, 0,4096,0,y, 0,0,4096,z)
    return bytes(out) + TAG


def track(keys):
    out = bytearray(pack('<H', len(keys)))
    for key in keys:
        out += pack('<'+'h'*len(key), *key)
    return out


def motion():
    # frame count, Y lift, body roll, head turn, arm roll, outer feather roll
    # An entire turn is 4096. End keys close each loop.
    clips = [
        (48, [0,-7,-1,6,0], [0,-25,0,25,0], [0,-850,0,850,0],
         [-35,-255,-35,220,-35], [-25,-165,120,270,-25]),
        (64, [0,-4,-6,-4,0], [0,-280,0,280,0], [0,1750,0,-1750,0],
         [-60,-140,-100,-140,-60], [-95,65,-95,65,-95]),
        (40, [0,6,-13,-2,0], [0,-65,60,30,0], [0,1400,0,500,0],
         [410,520,-350,-170,410], [380,420,-110,150,380]),
    ]
    data = bytearray()
    kinds = [0]*8
    for length, lift, bank, turn, flap, sweep in clips:
        times = [i*length//4 for i in range(5)]
        data += pack('<H', length)
        for name, _, _, _ in segments:
            root = name == 'body'
            kind = 6 if root else 4
            kinds[kind] += 1
            data += bytes([kind])
            if root:
                data += track([(t,0,v,0) for t,v in zip(times, lift)])
            if name == 'head':
                data += track([(t,x,0,4096) for t,x in zip(times, turn)])
                angles = [0,50,-20,-50,0]
            else:
                data += track([(0,0,0,4096)])
                if root:
                    angles = bank
                else:
                    sign = -1 if name.startswith('l') else 1
                    angles = [sign*a for a in (flap if name.endswith('arm') else sweep)]
            data += track(list(zip(times, angles)))
        data += pack('<H', 0)  # no material switches
    return pack('<2sH2H8HI', b'MT', 5, len(clips), len(segments), *kinds, len(data)) + data + TAG


if __name__ == '__main__':
    cli = argparse.ArgumentParser()
    cli.add_argument('--check', action='store_true', help='compare without changing files')
    check = cli.parse_args().check
    build()
    for name, contents in [('wren.mbac', model()), ('wren.mtra', motion())]:
        path = ROOT / name
        if check:
            if path.read_bytes() != contents:
                raise SystemExit('stale resource: ' + name)
        else:
            path.write_bytes(contents)
        print(name, len(contents), 'bytes')
    print(len(segments), 'bones,', sum(len(s[3]) for s in segments), 'vertices,',
          len(faces), 'triangles')
