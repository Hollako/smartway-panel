"""Check the supplied archive without running or flashing its contents."""
import hashlib, struct, zipfile
from pathlib import Path

path = Path("vendor/factory.archive")
assert hashlib.sha256(path.read_bytes()).hexdigest() == "1a17df0ccb85db43ed973c150e839e6b0ca5daea8b85a1eb15164d05f9a80e69"
with zipfile.ZipFile(path) as archive:
    assert archive.testzip() is None
    def read(name):
        return archive.read("43p-esp32 firmware-v1/" + name + ".bin")
    for name in ("bootloader", "lvgl_customer_sdk"):
        image = read(name)
        assert image[0] == 0xe9 and image[23] == 1
        assert hashlib.sha256(image[:-32]).digest() == image[-32:]
        print(name, "appended digest OK")
    parts = read("partition-table")
    for pos in range(0, len(parts), 32):
        if parts[pos:pos+2] == b"\xeb\xeb":
            assert hashlib.md5(parts[:pos]).digest() == parts[pos+16:pos+32]
            print("Partition table MD5 OK")
            break
        magic, typ, subtype, offset, size, label = struct.unpack_from("<HBBII16s", parts, pos)
        assert magic == 0x50aa
        print(label.rstrip(b"\0").decode(), hex(offset), hex(size))
    else:
        raise ValueError("Missing table digest")
