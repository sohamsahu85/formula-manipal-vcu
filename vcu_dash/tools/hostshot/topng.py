import glob, struct, sys, zlib
def chunk(t, d): return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d))
for p in glob.glob(sys.argv[1] + "/*.rgb"):
    raw = open(p, "rb").read()
    rows = b"".join(b"\0" + raw[y * 2400:(y + 1) * 2400] for y in range(480))
    png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", 800, 480, 8, 2, 0, 0, 0)) + chunk(b"IDAT", zlib.compress(rows, 9)) + chunk(b"IEND", b"")
    open(p[:-4] + ".png", "wb").write(png)
