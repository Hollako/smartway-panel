"""One development board only. No erase-all, factory app, NVS or SPIFFS writes."""
import argparse
import binascii
import hashlib
import io
import re
import struct
import time
from pathlib import Path
from types import SimpleNamespace

import esptool
from esptool.targets.esp32s3 import ESP32S3ROM
from verify_build import check

BACKUP = Path("vendor/factory-COM3.bin")
FACTORY_HASH = "11eb27932023a09763dda5a99b470e4ca5b059bf05d333d7411c040da0c5288c"
SLOT = 0x520000
STORAGE = 0xa20000


def require(ok, reason):
    if not ok:
        raise RuntimeError(reason)


def matches(dev, offset, data):
    return dev.flash_md5sum(offset, len(data)) == hashlib.md5(data).hexdigest()


def write_verified(dev, offset, data):
    if matches(dev, offset, data):
        print(f"Already verified {offset:#x}")
        return
    stream = io.BytesIO(data)
    stream.name = f"image-{offset:x}.bin"
    args = SimpleNamespace(addr_filename=[(offset, stream)], compress=True, no_compress=False,
                           force=False, erase_all=False, encrypt=False, encrypt_files=None,
                           ignore_flash_encryption_efuse_setting=False, no_stub=False,
                           flash_size="keep", flash_mode="keep", flash_freq="keep",
                           chip="esp32s3", no_progress=True)
    esptool.cmds.write_flash(dev, args)
    require(matches(dev, offset, data), "Readback digest mismatch")


def boot_log(dev, mode):
    dev.hard_reset()
    port = dev._port
    port.baudrate = 115200
    port.timeout = 0.5
    end = time.monotonic() + 32
    with Path(f"vendor/gen1-{mode}-boot.log").open("w", encoding="utf8") as log:
        while time.monotonic() < end:
            line = port.readline().decode(errors="replace").strip()
            if re.search(r"(?i)ssid|password|passphrase|credential|token", line):
                continue
            if re.search(r"Project name:|App version:|Loaded app from|CH390 (OK|started)|GT911|"
                         r"backlight LEDC|smartway:|background I/O task started|sta ip:|got ip|"
                         r"panic|Guru Meditation|abort\(|Backtrace|SPIFFS|ELF file SHA256|"
                         r"watchdog|Restarting|AHT20 ready|^E \(", line):
                print(line, flush=True)
                print(line, file=log, flush=True)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("mode", choices=["inspect", "demo", "setup", "factory"])
    mode = parser.parse_args().mode
    backup = BACKUP.read_bytes()
    require(hashlib.sha256(backup).hexdigest() == FACTORY_HASH, "Wrong recovery backup")
    if mode in ("demo", "setup"):
        root = Path("C:/esp/sm43g1" + mode)
        build = root / "build"
        check(build)
        name = "smartway_sm43p_g1" if mode == "setup" else "lvgl_customer_sdk"
        app = (build / (name + ".bin")).read_bytes()
        require(app[80:112].split(b"\0")[0] == name.encode(), "Project mismatch")
        config = (root / "sdkconfig").read_text().splitlines()
        for line in ("CONFIG_BOARD_ETH_CH390_CS_VIA_IO_EXPANDER=y", "CONFIG_BOARD_ETH_CH390_INT_PIN=6",
                     "# CONFIG_APP_FEATURE_MQTT is not set", "CONFIG_ESPTOOLPY_FLASHSIZE_16MB=y"):
            require(line in config, line)
        require((build / "storage.bin").read_bytes() == backup[STORAGE:STORAGE+(5<<20)], "Different SPIFFS")
        if mode == "setup":
            require("CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE=y" in config, "Need rollback")
            boot = (build / "bootloader/bootloader.bin").read_bytes()
            require(boot[:4] == backup[:4], "Different flash parameters")

    dev = ESP32S3ROM("COM3", 115200)
    dev.connect()
    try:
        require(bytes(dev.read_mac()).hex() == "a4cb8ff717b0", "Wrong panel")
        require(not dev.get_secure_boot_enabled() and not dev.get_flash_encryption_enabled(),
                "Protected flash, stop")
        dev = dev.run_stub()
        dev.change_baud(921600)
        dev.flash_set_parameters(16 << 20)
        require(dev.flash_id() & 0xffffff == 0x184046, "Flash ID mismatch")
        for start, end in [(0x8000,0x8c00),(0xf000,0x10000),(0x20000,SLOT),(STORAGE,STORAGE+(5<<20))]:
            require(matches(dev,start,backup[start:end]), f"Factory mismatch at {start:#x}")
            print(f"Factory region verified {start:#x}", flush=True)
        # Factory entry 1 (valid OTA_0) stays intact. Sequence 2 selects OTA_1.
        seq = struct.pack("<I", 2)
        entry = seq + b"\xff"*20 + struct.pack("<II", 2, binascii.crc32(seq,0xffffffff))
        sector = entry.ljust(4096,b"\xff")
        blank = backup[0x10000:0x11000]
        require(matches(dev,0x10000,blank) or matches(dev,0x10000,sector), "Unexpected OTA state")
        if mode == "inspect":
            require(matches(dev,0,backup[:0x8000]), "Bootloader differs")
            require(matches(dev,SLOT,backup[SLOT:STORAGE]), "Second slot differs")
            print("Backup and inactive slot verified, no changes")
            return
        if mode == "factory":
            write_verified(dev, 0x10000, blank)
            write_verified(dev, 0, backup[:0x8000])
        else:
            # Select intact factory slot during installation in case USB is interrupted.
            write_verified(dev, 0x10000, blank)
            write_verified(dev, SLOT, app)
            if mode == "setup":
                write_verified(dev, 0, boot)
            write_verified(dev, 0x10000, sector)
    finally:
        try:
            boot_log(dev, mode)
        finally:
            dev._port.close()


if __name__ == "__main__":
    main()
