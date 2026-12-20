"""Verify the complete SM43P build output locally without opening a serial port."""
import hashlib
from pathlib import Path
import sys


def check(build):
    files = {}
    for line in (build / "flash_args").read_text().splitlines():
        if line.startswith("0x"):
            addr, name = line.split(maxsplit=1)
            files[int(addr, 16)] = build / name
    limits = {0: 0x8000, 0x8000: 0x1000, 0xf000: 0x2000,
              0x20000: 5 << 20, 0xa20000: 5 << 20}
    if files.keys() != limits.keys():
        raise ValueError("Unexpected demo image layout")
    for addr, path in sorted(files.items()):
        data = path.read_bytes()
        if not 0 < len(data) <= limits[addr]:
            raise ValueError(f"Invalid size for {path}")
        if addr in (0, 0x20000):
            if (len(data) < 56 or data[0] != 0xe9 or data[23] != 1 or
                    hashlib.sha256(data[:-32]).digest() != data[-32:]):
                raise ValueError(f"Invalid ESP image or digest for {path}")
        digest = hashlib.sha256(data).hexdigest()
        if addr == 0x8000 and digest != "268864c94407e4cfeceb9fa16c144b23f236a6b47c3071349146884bdffd486e":
            raise ValueError("Partition table differs from the recorded factory layout")
        print(f"{addr:#08x} {path.name} {len(data)} bytes SHA256 {digest}")


if __name__ == "__main__":
    check(Path(sys.argv[1]))
