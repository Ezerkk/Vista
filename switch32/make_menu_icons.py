# White glyphs for the in-game menu, drawn with signed distance fields.
import math, struct, sys, zlib

N = 128

def png(path, pixels):
    raw = b''.join(b'\x00' + bytes(row) for row in pixels)
    def chunk(t, d):
        c = struct.pack('>I', len(d)) + t + d
        return c + struct.pack('>I', zlib.crc32(t + d) & 0xffffffff)
    data = b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', N, N, 8, 6, 0, 0, 0)) \
        + chunk(b'IDAT', zlib.compress(raw, 9)) + chunk(b'IEND', b'')
    open(path, 'wb').write(data)

def circle(px, py, cx, cy, r): return math.hypot(px - cx, py - cy) - r
def box(px, py, cx, cy, hx, hy, r=0):
    qx, qy = abs(px - cx) - hx + r, abs(py - cy) - hy + r
    return math.hypot(max(qx, 0), max(qy, 0)) + min(max(qx, qy), 0) - r
def segment(px, py, ax, ay, bx, by, r):
    pax, pay, bax, bay = px - ax, py - ay, bx - ax, by - ay
    h = max(0, min(1, (pax * bax + pay * bay) / (bax * bax + bay * bay)))
    return math.hypot(pax - bax * h, pay - bay * h) - r
def polygon(px, py, v):
    d = (px - v[0][0]) ** 2 + (py - v[0][1]) ** 2
    s = 1
    j = len(v) - 1
    for i in range(len(v)):
        ex, ey = v[j][0] - v[i][0], v[j][1] - v[i][1]
        wx, wy = px - v[i][0], py - v[i][1]
        h = max(0, min(1, (wx * ex + wy * ey) / (ex * ex + ey * ey)))
        bx, by = wx - ex * h, wy - ey * h
        d = min(d, bx * bx + by * by)
        c1, c2, c3 = py >= v[i][1], py < v[j][1], ex * wy > ey * wx
        if (c1 and c2 and c3) or (not c1 and not c2 and not c3):
            s = -s
        j = i
    return s * math.sqrt(d)
def ring_arc(px, py, cx, cy, r, w, gap_deg):
    # a ring with a gap at the top
    d = abs(math.hypot(px - cx, py - cy) - r) - w
    ang = math.degrees(math.atan2(px - cx, -(py - cy)))  # 0 at top
    if abs(ang) < gap_deg:
        # distance to the gap's end caps
        a = math.radians(gap_deg)
        e1 = (cx + r * math.sin(a), cy - r * math.cos(a))
        e2 = (cx - r * math.sin(a), cy - r * math.cos(a))
        d = min(math.hypot(px - e1[0], py - e1[1]), math.hypot(px - e2[0], py - e2[1])) - w
    return d

def rounded(d, r): return d - r

def pad(px, py, dx, dy):
    # a cross of four arms 30 wide reaching 50 from the middle: its outline,
    # and the arm that points (dx, dy) filled
    cross = min(box(px, py, 64, 64, 15, 50, 5), box(px, py, 64, 64, 50, 15, 5))
    arm = box(px, py, 64 + dx * 32, 64 + dy * 32, 15 if dx == 0 else 18, 15 if dy == 0 else 18, 5)
    return min(abs(cross) - 3.5, arm)

GLYPHS = {
    # a rounded play triangle
    'resume': lambda x, y: rounded(polygon(x, y, [(46, 34), (46, 94), (96, 64)]), 6),
    # a house: roof and walls, with a door
    'home': lambda x, y: max(min(rounded(polygon(x, y, [(64, 24), (104, 60), (24, 60)]), 3),
                                box(x, y, 64, 78, 28, 24, 5)),
                            -box(x, y, 64, 88, 9, 15, 3)),
    # the power symbol
    'close': lambda x, y: min(ring_arc(x, y, 64, 68, 32, 6.5, 34), segment(x, y, 64, 22, 64, 62, 6.5)),
    # three sliders
    'settings': lambda x, y: min(
        segment(x, y, 26, 40, 102, 40, 4), circle(x, y, 48, 40, 11),
        segment(x, y, 26, 64, 102, 64, 4), circle(x, y, 82, 64, 11),
        segment(x, y, 26, 88, 102, 88, 4), circle(x, y, 58, 88, 11)),
    # a trophy cup
    'trophy': lambda x, y: min(
        max(box(x, y, 64, 44, 24, 22, 4), -box(x, y, 64, 70, 40, 6)) if y < 64 else rounded(polygon(x, y, [(40, 62), (88, 62), (70, 82), (58, 82)]), 2),
        max(circle(x, y, 38, 46, 14), -circle(x, y, 38, 46, 7)) if x < 44 else 99,
        max(circle(x, y, 90, 46, 14), -circle(x, y, 90, 46, 7)) if x > 84 else 99,
        box(x, y, 64, 90, 6, 10),
        box(x, y, 64, 104, 22, 6, 3)),
    # a four-point sparkle and a small one
    'cheats': lambda x, y: min(
        rounded(polygon(x, y, [(58, 20), (68, 52), (98, 62), (68, 72), (58, 104), (48, 72), (18, 62), (48, 52)]), 2),
        rounded(polygon(x, y, [(98, 18), (102, 30), (114, 34), (102, 38), (98, 50), (94, 38), (82, 34), (94, 30)]), 1)),
    # a pointer
    'mouse': lambda x, y: rounded(polygon(x, y, [(38, 22), (38, 98), (58, 80), (72, 108), (84, 102), (70, 74), (96, 72)]), 3),
    # arrows either side of a setting's value
    'arrow_left': lambda x, y: min(segment(x, y, 80, 28, 44, 64, 9), segment(x, y, 44, 64, 80, 100, 9)),
    'arrow_right': lambda x, y: min(segment(x, y, 48, 28, 84, 64, 9), segment(x, y, 84, 64, 48, 100, 9)),
    # two frames, one ahead of the other
    'framegen': lambda x, y: min(
        max(box(x, y, 52, 54, 30, 22, 6), -box(x, y, 52, 54, 22, 14, 2)),
        box(x, y, 78, 78, 30, 22, 6)),
    # Touch buttons: the D-pad (its cross drawn round, the direction filled)
    # and + and -, in a spot's disc
    'pad_up': lambda x, y: pad(x, y, 0, -1),
    'pad_down': lambda x, y: pad(x, y, 0, 1),
    'pad_left': lambda x, y: pad(x, y, -1, 0),
    'pad_right': lambda x, y: pad(x, y, 1, 0),
    'plus': lambda x, y: min(segment(x, y, 64, 26, 64, 102, 11), segment(x, y, 26, 64, 102, 64, 11)),
    'minus': lambda x, y: segment(x, y, 26, 64, 102, 64, 11),
}

out = sys.argv[1]
for name, sdf in GLYPHS.items():
    pixels = []
    for py in range(N):
        row = []
        for px in range(N):
            d = sdf(px + 0.5, py + 0.5)
            a = max(0.0, min(1.0, 0.5 - d))
            row += [255, 255, 255, int(round(a * 255))]
        pixels.append(row)
    png(f'{out}/qm_{name}.png', pixels)
    print('wrote', name)
