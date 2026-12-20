import struct, sys, zlib, glob, re
def read(f):
    b = open(f, "rb").read(); return b[b.index(b"255\n") + 4:]
def png(path, w, h, rows):
    c = lambda t, d: struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d))
    open(path, "wb").write(b"\x89PNG\r\n\x1a\n" + c(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)) + c(b"IDAT", zlib.compress(b"".join(b"\0" + r for r in rows))) + c(b"IEND", b""))
fs = sorted(glob.glob("out/*.ppm"), key=lambda f: (int(re.search(r"(\d+)-", f)[1]), f)); n = 6; S = 466 * 3
rows = []
for i in range(0, len(fs), n):
    g = [read(f) for f in fs[i:i + n]] + [b"\x3c" * (S * 466)] * (n - len(fs[i:i + n]))
    rows += [b"".join(p[y * S:(y + 1) * S] for p in g) for y in range(466)]
png("out/all.png", 466 * n, len(rows), rows)
