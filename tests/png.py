"""Reads 8-bit RGB and RGBA PNG files, and counts pixels of a color."""
import struct
import zlib


def read_png(path):
    data = open(path, "rb").read()
    position, packed = 8, b""
    while position < len(data):
        length, kind = struct.unpack(">I4s", data[position:position + 8])
        body = data[position + 8:position + 8 + length]
        if kind == b"IHDR":
            width, height, _, color_type = struct.unpack(">IIBB", body[:10])
        elif kind == b"IDAT":
            packed += body
        position += 12 + length
    size = 4 if color_type == 6 else 3
    stride, raw = width * size, zlib.decompress(packed)
    rows, above = [], bytearray(stride)
    for y in range(height):
        start = y * (stride + 1)
        kind, row = raw[start], bytearray(raw[start + 1:start + 1 + stride])
        for i in range(stride if kind else 0):
            left = row[i - size] if i >= size else 0
            up, corner = above[i], above[i - size] if i >= size else 0
            if kind == 1:
                guess = left
            elif kind == 2:
                guess = up
            elif kind == 3:
                guess = (left + up) // 2
            else:
                a, b, c = abs(up - corner), abs(left - corner), abs(left + up - 2 * corner)
                guess = left if a <= b and a <= c else up if b <= c else corner
            row[i] = (row[i] + guess) & 255
        rows.append(bytes(row))
        above = row
    return width, height, rows, size


def count_color(path, rgb, tolerance=30):
    """Looks at every other pixel of each row."""
    width, _, rows, size = read_png(path)
    return sum(all(abs(row[x + c] - rgb[c]) <= tolerance for c in range(3)) for row in rows for x in range(0, width * size, size * 2))
