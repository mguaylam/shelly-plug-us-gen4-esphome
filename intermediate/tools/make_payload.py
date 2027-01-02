#!/usr/bin/env python3
"""Split an ESPHome firmware.factory.bin into the three embedded payloads."""
import hashlib, pathlib, struct, sys

def image_len(b):
    n, o = b[1], 24
    for _ in range(n):
        o += 8 + struct.unpack_from("<I", b, o + 4)[0]
    o = (o + 16) & ~15          # checksum, padded to 16
    return o + (32 if b[23] else 0)

f = pathlib.Path(sys.argv[1]).read_bytes()
out = pathlib.Path(__file__).parent.parent / "main" / (sys.argv[2] if len(sys.argv) > 2 else "payload")
out.mkdir(exist_ok=True)
assert f[0] == 0xE9 and f[3] >> 4 == 3, "bootloader header must say 8 MB"
assert f[0x8000:0x8002] == b"\xaa\x50" and f[0x10000] == 0xE9
app = f[0x10000:]
TABLE = [(1, 0, 0x9000, 0x2000), (1, 1, 0xB000, 0x1000), (0, 0x10, 0x10000, 0x3C0000),
         (0, 0x11, 0x3D0000, 0x3C0000), (1, 2, 0x790000, 0x70000)]
t = f[0x8000:0x8C00]
assert [struct.unpack_from("<BBII", t, i * 32 + 2) for i in range(5)] == TABLE, "not the ESPHome default 8 MB table"
assert t[160:162] == b"\xeb\xeb" and t[176:192] == hashlib.md5(t[:160]).digest(), "table MD5"
for name, b in (("bootloader", f), ("app", app)):
    n = image_len(b)
    assert b[23] == 1 and hashlib.sha256(b[:n - 32]).digest() == b[n - 32:n], f"{name} SHA-256"
(out / "bootloader.bin").write_bytes(f[:image_len(f)])
(out / "partition-table.bin").write_bytes(f[0x8000:0x8C00])
(out / "app.bin").write_bytes(app[:image_len(app)])
for p in sorted(out.iterdir()):
    print(p.name, p.stat().st_size)
