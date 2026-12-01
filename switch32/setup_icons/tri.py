# The shader compiler's setup icon (make.sh runs it: python3 tri.py OUT.rgba):
# the first triangle every graphics program draws, its corners red, green and
# blue, blended across it, on a night-blue tile. 256x256 RGBA, 4x4 samples a pixel.
import struct, math, sys
N, SS = 256, 4
A, B, C = (128, 52), (206, 188), (50, 188)
CA, CB, CC = (255, 48, 96), (40, 224, 120), (48, 120, 255)
def bary(px, py):
    (x1, y1), (x2, y2), (x3, y3) = A, B, C
    d = (y2 - y3) * (x1 - x3) + (x3 - x2) * (y1 - y3)
    l1 = ((y2 - y3) * (px - x3) + (x3 - x2) * (py - y3)) / d
    l2 = ((y3 - y1) * (px - x3) + (x1 - x3) * (py - y3)) / d
    return l1, l2, 1 - l1 - l2
def edge_dist(px, py):
    best = 1e9
    for (x1, y1), (x2, y2) in ((A, B), (B, C), (C, A)):
        dx, dy = x2 - x1, y2 - y1
        t = max(0, min(1, ((px - x1) * dx + (py - y1) * dy) / (dx * dx + dy * dy)))
        best = min(best, math.hypot(px - x1 - t * dx, py - y1 - t * dy))
    return best
top, bot = (52, 60, 120), (16, 18, 48)
out = bytearray()
for y in range(N):
    for x in range(N):
        r = g = b = 0.0
        for sy in range(SS):
            for sx in range(SS):
                px, py = x + (sx + 0.5) / SS, y + (sy + 0.5) / SS
                t = py / N
                br = [top[i] + (bot[i] - top[i]) * t for i in range(3)]
                # light from the top left
                hl = max(0.0, 1 - math.hypot(px - 70, py - 10) / 220) ** 2 * 0.28
                br = [c + (255 - c) * hl for c in br]
                l1, l2, l3 = bary(px, py)
                inside = min(l1, l2, l3) >= 0
                # the triangle's glow on the tile
                cx, cy = 128, 143
                glow = max(0.0, 1 - math.hypot(px - cx, py - cy) / 120) ** 2 * 0.35
                br = [c + (gc - c) * glow for c, gc in zip(br, (120, 110, 200))]
                if inside:
                    # blended in linear light, as a GPU with sRGB targets does
                    lin = lambda c: (c / 255) ** 2.2
                    col = [(l1 * lin(CA[i]) + l2 * lin(CB[i]) + l3 * lin(CC[i])) ** (1 / 2.2) * 255 for i in range(3)]
                    ed = edge_dist(px, py)
                    if ed < 2.2:  # a fine light rim
                        col = [c + (255 - c) * 0.22 * (1 - ed / 2.2) for c in col]
                    br = col
                else:
                    # its soft shadow, a little below
                    l1s, l2s, l3s = bary(px, py - 7)
                    if min(l1s, l2s, l3s) > -0.06:
                        k = 0.22 * min(1.0, (min(l1s, l2s, l3s) + 0.06) / 0.06)
                        br = [c * (1 - k) for c in br]
                r += br[0]; g += br[1]; b += br[2]
        n = SS * SS
        out += bytes((int(r / n), int(g / n), int(b / n), 255))
open(sys.argv[1], "wb").write(out)
