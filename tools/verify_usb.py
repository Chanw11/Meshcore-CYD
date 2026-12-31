"""Offline verification for this project's merged ESP32 USB images. No serial access."""
from io import BytesIO
from pathlib import Path
import hashlib
import struct
import sys

from esptool.bin_image import ESP32FirmwareImage


def verify(data):
    if not 0x10000 < len(data) <= 0x200000:
        raise ValueError("Unexpected merged firmware size")
    partitions = {}
    for offset in range(0x8000, 0x9000, 32):
        magic, kind, sub, start, size, name = struct.unpack_from("<HBBII16s", data, offset)
        if magic != 0x50AA:
            break
        partitions[name.rstrip(b"\0")] = (kind, sub, start, size)
    if (partitions.get(b"app0") != (0, 16, 0x10000, 0x1F0000)
            or partitions.get(b"app1") != (0, 17, 0x200000, 0x1F0000)
            or partitions.get(b"nvs") != (1, 2, 0x3F0000, 0x10000)):
        raise ValueError("Unexpected partition layout")
    for start, end in [(0x1000, 0x8000), (0x10000, len(data))]:
        image = ESP32FirmwareImage(BytesIO(data[start:end]))
        image.verify()
        if image.checksum != image.calculate_checksum():
            raise ValueError(f"Checksum mismatch at {start:#x}")
        if image.append_digest and image.stored_digest != image.calc_digest:
            raise ValueError(f"Image digest mismatch at {start:#x}")
    if not image.append_digest:
        raise ValueError("Expected application digest")
    return hashlib.sha256(data).hexdigest()


if __name__ == "__main__":
    if not sys.argv[1:]:
        raise SystemExit("Pass at least one .factory.bin path")
    for arg in sys.argv[1:]:
        path = Path(arg)
        print(verify(path.read_bytes()), path.name)
