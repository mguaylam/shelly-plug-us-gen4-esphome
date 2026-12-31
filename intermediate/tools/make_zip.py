#!/usr/bin/env python3
"""Pack the built intermediate into a zip the stock Shelly updater accepts."""
import hashlib, json, pathlib, sys, time, zipfile
root = pathlib.Path(__file__).parent.parent
b = root / (sys.argv[2] if len(sys.argv) > 2 else "build")
FS = 0xE0000
files = {
    "bootloader.bin": (b / "bootloader/bootloader.bin").read_bytes(),
    "partition-table.bin": (b / "partition_table/partition-table.bin").read_bytes().ljust(4096, b"\xff"),
    "otadata.bin": b"\xff" * 0x2000,
    "app.bin": (b / "intermediate.bin").read_bytes(),
    "fs.img": b"\xff" * FS,
}
assert len(files["bootloader.bin"]) <= 0x8000 and len(files["app.bin"]) <= 0x300000
for f in sorted((root / "main/payload").iterdir()):
    assert f.read_bytes() in files["app.bin"], f"{f.name} is not in this build: rebuild first"
if "FORCE_FAIL=0" not in (b / "compile_commands.json").read_text():
    if "--test" not in sys.argv:
        sys.exit("this is a test build that fails on purpose (pass --test to pack it)")
def part(kind, src, **kw):
    d = files[src]
    return {"type": kind, "src": src, "size": len(d), "cs_sha256": hashlib.sha256(d).hexdigest(), "encrypt": False, **kw}
now = time.gmtime()
manifest = {
    "name": "PlugUSG4", "platform": "esp32c6", "version": "99.0.0",
    "build_id": time.strftime("%Y%m%d-%H%M%S", now) + "/esphome-intermediate",
    "build_timestamp": time.strftime("%Y-%m-%dT%H:%M:%SZ", now),
    "parts": {
        "boot": part("boot", "bootloader.bin", addr=0, min_version="99.0.0"),
        "pt": part("pt", "partition-table.bin", addr=0x10000),
        "otadata": part("otadata", "otadata.bin", ptn="otadata"),
        "nvs": {"type": "nvs", "size": 0xC000, "fill": 255, "ptn": "nvs"},
        "app": part("app", "app.bin", ptn="app_0"),
        "fs": part("fs", "fs.img", ptn="fs_0", fs_size=FS),
    },
    "compatible": "PlugUSG4*",
}
with zipfile.ZipFile(sys.argv[1], "w", zipfile.ZIP_STORED) as z:
    z.writestr("manifest.json", json.dumps(manifest, indent=1))
    for n, d in files.items():
        z.writestr(n, d)
