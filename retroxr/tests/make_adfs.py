"""Make three blank 880K DOS ADFs (901120 bytes) with distinct contents.

Each has a DOS\\0 bootblock with a valid checksum (no boot code, so the Kickstart
asks for a Workbench disk rather than booting it) and a marker string in block 2.
"""
import struct
import sys
from pathlib import Path

SIZE = 901120


def bootblock_checksum(bb: bytes) -> int:
    s = 0
    for i in range(0, 1024, 4):
        if i == 4:
            continue
        s += struct.unpack_from(">I", bb, i)[0]
        if s > 0xFFFFFFFF:
            s = (s + 1) & 0xFFFFFFFF
    return (~s) & 0xFFFFFFFF


def make(path: Path, marker: str) -> None:
    img = bytearray(SIZE)
    img[0:4] = b"DOS\0"
    struct.pack_into(">I", img, 8, 880)
    struct.pack_into(">I", img, 4, bootblock_checksum(bytes(img[0:1024])))
    m = marker.encode()
    img[1024:1024 + len(m)] = m
    path.write_bytes(img)


out = Path(sys.argv[1])
out.mkdir(parents=True, exist_ok=True)
for name in ("A", "B", "C"):
    make(out / f"disk{name}.adf", f"RETROXR TEST DISK {name}")
print("[adfs] written to", out)
