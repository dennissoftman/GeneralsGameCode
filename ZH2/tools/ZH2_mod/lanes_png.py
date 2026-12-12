"""Draw a ZH 2.0 lane dump (ZH2_LANES_DUMP=<file>) as a PNG: the ground grid and the AI's attack lanes.

  python -I ZH2\\tools\\ZH2_mod\\lanes_png.py lanes.txt lanes.png [--from N] [--scale 2]

Dark = no ground route, light = open ground, grey = structures, blue = bridges, numbers = start positions.
Lanes from start --from (default: the first start) to every other start: red = most direct ("Center"),
green = second ("Flank"), blue = third ("Backdoor"). Outlines: the skirmish script areas, white = inner
perimeter, orange = outer perimeter, purple = combat zone.
"""
import argparse
import struct
import zlib

COLORS = {'#': (40, 40, 40), '.': (214, 200, 160), ':': (170, 150, 120), 'o': (120, 120, 120), '=': (90, 130, 200)}
LANE_COLORS = [(220, 30, 30), (30, 170, 30), (40, 80, 230)]
AREA_COLORS = {'InnerPerimeter': (255, 255, 255), 'OuterPerimeter': (255, 140, 0), 'CombatZone': (160, 60, 200)}


def read_dump(path):
    rows, starts, lanes, areas = [], {}, [], []
    with open(path, encoding='latin1') as f:
        w, h, _ = f.readline().split()[1:4]
        w, h = int(w), int(h)
        for _ in range(h):
            rows.append(f.readline().rstrip('\n'))
        for line in f:
            p = line.split()
            if p[0] == 'start':
                starts[int(p[1])] = (int(p[2]), int(p[3]))
            elif p[0] == 'lane':
                pts = [float(v) for v in p[4:]]
                lanes.append((int(p[1]), int(p[2]), int(p[3]), list(zip(pts[0::2], pts[1::2]))))
            elif p[0] == 'area':
                pts = [float(v) for v in p[2:]]
                areas.append((p[1], list(zip(pts[0::2], pts[1::2]))))
    return w, h, rows, starts, lanes, areas


def write_png(path, w, h, pixels):
    raw = b''.join(b'\x00' + bytes(v for px in pixels[y * w:(y + 1) * w] for v in px) for y in range(h))

    def chunk(kind, data):
        c = struct.pack('>I', len(data)) + kind + data
        return c + struct.pack('>I', zlib.crc32(kind + data) & 0xffffffff)

    png = b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 2, 0, 0, 0))
    png += chunk(b'IDAT', zlib.compress(raw, 9)) + chunk(b'IEND', b'')
    with open(path, 'wb') as f:
        f.write(png)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('dump')
    ap.add_argument('png')
    ap.add_argument('--from', dest='src', type=int)
    ap.add_argument('--scale', type=int, default=2)
    a = ap.parse_args()
    w, h, rows, starts, lanes, areas = read_dump(a.dump)
    s = a.scale
    W, H = w * s, h * s
    px = [(0, 0, 0)] * (W * H)

    def put(x, y, c, r=0):
        for yy in range(int(y * s) - r, int(y * s) + r + 1):
            for xx in range(int(x * s) - r, int(x * s) + r + 1):
                if 0 <= xx < W and 0 <= yy < H:
                    px[(H - 1 - yy) * W + xx] = c   # map y grows north; image rows grow south

    for y, row in enumerate(rows):
        for x, ch in enumerate(row):
            c = COLORS.get(ch, (255, 0, 255))
            for yy in range(s):
                for xx in range(s):
                    px[(H - 1 - (y * s + yy)) * W + x * s + xx] = c
    src = a.src if a.src is not None else (min(starts) if starts else 0)

    def line(pts, c, r):
        for (x0, y0), (x1, y1) in zip(pts, pts[1:]):
            n = int(max(abs(x1 - x0), abs(y1 - y0)) * s) + 1
            for i in range(n + 1):
                put(x0 + (x1 - x0) * i / n, y0 + (y1 - y0) * i / n, c, r)

    for name, pts in areas:
        kind = next((k for k in AREA_COLORS if name.startswith(k)), None)
        if kind and pts:
            line(pts + pts[:1], AREA_COLORS[kind], 0)
    for frm, to, k, pts in lanes:
        if frm == src:
            line(pts, LANE_COLORS[k % 3], 1)
    for i, (x, y) in starts.items():
        put(x, y, (255, 255, 255) if i == src else (255, 220, 0), 4)
    write_png(a.png, W, H, px)
    print(f'{a.png}: {W}x{H}, starts {sorted(starts)}, lanes from {src}: '
          f'{sum(1 for l in lanes if l[0] == src)}')


if __name__ == '__main__':
    main()
