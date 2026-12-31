"""Draws assets/icon.svg into assets/icon.ico (standard library only).

Knows just what the icon uses: <rect> with x, y, width, height, rx and <circle> with cx, cy, r, filled with #RRGGBB.
"""
import pathlib
import struct
import xml.etree.ElementTree as ET
import zlib

ASSETS = pathlib.Path(__file__).resolve().parent.parent / "assets"
SIZES = (16, 20, 24, 32, 40, 48, 64, 256)
SAMPLES = 8  # per pixel and axis


def read_shapes(path):
    root = ET.parse(path).getroot()
    shapes = []
    for node in root:
        tag = node.tag.rsplit("}", 1)[-1]
        color = tuple(bytes.fromhex(node.get("fill")[1:]))
        if tag == "rect":
            x, y, w, h, r = (float(node.get(k, 0)) for k in ("x", "y", "width", "height", "rx"))
        elif tag == "circle":
            cx, cy, r = (float(node.get(k)) for k in ("cx", "cy", "r"))
            x, y, w, h = cx - r, cy - r, 2 * r, 2 * r
        else:
            raise SystemExit(f"icon.svg: <{tag}> is not supported")
        shapes.append((x, y, w, h, r, color))
    return float(root.get("viewBox").split()[2]), shapes


def covers(shape, px, py):
    x, y, w, h, r, _ = shape
    if not (x <= px <= x + w and y <= py <= y + h):
        return False
    dx = max(x + r - px, 0, px - (x + w - r))
    dy = max(y + r - py, 0, py - (y + h - r))
    return dx * dx + dy * dy <= r * r


def draw(size, view, shapes):
    rows = []
    for row in range(size):
        line = bytearray([0])  # PNG filter: none
        for column in range(size):
            total, hits = [0, 0, 0], 0
            for i in range(SAMPLES * SAMPLES):
                px = (column + (i % SAMPLES + 0.5) / SAMPLES) * view / size
                py = (row + (i // SAMPLES + 0.5) / SAMPLES) * view / size
                top = next((s for s in reversed(shapes) if covers(s, px, py)), None)
                if top:
                    hits += 1
                    total = [t + c for t, c in zip(total, top[5])]
            line += bytes(round(t / hits) for t in total) + bytes([round(255 * hits / SAMPLES**2)]) if hits else b"\0\0\0\0"
        rows.append(bytes(line))
    return b"".join(rows)


def png(size, data):
    def chunk(kind, body):
        return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body))

    header = struct.pack(">IIBBBBB", size, size, 8, 6, 0, 0, 0)
    return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header) + chunk(b"IDAT", zlib.compress(data, 9)) + chunk(b"IEND", b"")


def main():
    view, shapes = read_shapes(ASSETS / "icon.svg")
    images = [png(size, draw(size, view, shapes)) for size in SIZES]
    offset = 6 + 16 * len(images)
    icon = struct.pack("<HHH", 0, 1, len(images))
    for size, image in zip(SIZES, images):
        icon += struct.pack("<BBBBHHII", size % 256, size % 256, 0, 0, 1, 32, len(image), offset)
        offset += len(image)
    (ASSETS / "icon.ico").write_bytes(icon + b"".join(images))


if __name__ == "__main__":
    main()
