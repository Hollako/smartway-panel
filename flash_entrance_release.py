"""Install a verified SmartWay app in the inactive slot of the Entrance panel."""
import argparse
import binascii
import hashlib
from pathlib import Path
import re
import struct

from esptool.targets.esp32s3 import ESP32S3ROM

from flash_development import boot_log, matches, require, write_verified

PROJECT = b"smartway_sm43p_g1"
BOOTLOADER = Path("C:/esp/sm43g1setup/build/bootloader/bootloader.bin")
PARTITIONS = Path("C:/esp/sm43g1setup/build/partition_table/partition-table.bin")
OTA_META = (0xf000, 0x10000)
APP_SLOTS = (0x20000, 0x520000)
SLOT_SIZE = 0x500000
SECTOR_SIZE = 0x1000

def read_entry(sector):
    seq, state, crc = struct.unpack_from("<I20xII", sector)
    if seq in (0, 0xffffffff) or crc != binascii.crc32(sector[:4], 0xffffffff):
        return None
    return seq, state

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("port")
    parser.add_argument("image", type=Path)
    parser.add_argument("sha256")
    parser.add_argument("--sequence", type=int, default=4)
    parser.add_argument("--bootloader-region-sha256",
                        help="SHA-256 of the verified installed bootloader region (0x0000–0x7fff)")
    parser.add_argument("--verify", action="store_true", help="Read back the active OTA state without writing")
    args = parser.parse_args()
    image = args.image.read_bytes()
    require(hashlib.sha256(image).hexdigest() == args.sha256.lower(), "Unexpected image SHA-256")
    require(512 < len(image) <= SLOT_SIZE and image[80:112].split(b"\0")[0] == PROJECT,
            "Wrong application or slot size")
    expected_version = f"smartway-{args.sequence}".encode("ascii")
    require(args.sequence > 0 and image[48:80].split(b"\0")[0] == expected_version,
            "Unexpected SmartWay release version")

    dev = ESP32S3ROM(args.port, 115200)
    dev.connect()
    verified_panel = False
    try:
        require(bytes(dev.read_mac()).hex() == "a4cb8ff717b0", "Wrong panel MAC")
        verified_panel = True
        require(not dev.get_secure_boot_enabled() and not dev.get_flash_encryption_enabled(),
                "Protected flash, stop")
        dev = dev.run_stub()
        dev.change_baud(921600)
        dev.flash_set_parameters(16 << 20)
        require(dev.flash_id() & 0xffffff == 0x184046, "Unexpected flash ID")
        if args.bootloader_region_sha256:
            require(re.fullmatch(r"[0-9a-fA-F]{64}", args.bootloader_region_sha256),
                    "Invalid installed bootloader SHA-256")
            region = dev.read_flash(0, 0x8000)
            require(hashlib.sha256(region).hexdigest() == args.bootloader_region_sha256.lower(),
                    "Installed bootloader region differs from the verified baseline")
        else:
            require(matches(dev, 0, BOOTLOADER.read_bytes()), "Bootloader mismatch")
        require(matches(dev, 0x8000, PARTITIONS.read_bytes()), "Partition table mismatch")

        sectors = [dev.read_flash(offset, SECTOR_SIZE) for offset in OTA_META]
        entries = [read_entry(sector) for sector in sectors]
        eligible = [(entry[0], index, entry[1]) for index, entry in enumerate(entries)
                    if entry and entry[1] in (0, 1, 2, 0xffffffff)]
        require(eligible, "No usable OTA boot record")
        require(len(eligible) == 1 or eligible[0][0] != eligible[1][0], "Ambiguous OTA boot record")
        seq, active_index, state = max(eligible)
        require(state in (2, 0xffffffff) and seq < 0xfffffffd, "Current OTA slot is not settled")
        active_slot = (seq - 1) % 2
        active_header = dev.read_flash(APP_SLOTS[active_slot], 128)
        require(active_header[80:112].split(b"\0")[0] == PROJECT, "Current app is not SmartWay")
        current = active_header[48:80].split(b"\0")[0]
        print(f"Verified Entrance, current app {current.decode(errors='replace')}, active slot {active_slot}", flush=True)
        if args.verify:
            require(state == 2 and current == expected_version, "Release did not complete trial acceptance")
            require(matches(dev, APP_SLOTS[active_slot], image), "Active application readback differs")
            print(f"Verified release {args.sequence} is active and marked valid.", flush=True)
            return
        require(current != expected_version, "Release is already active. Use --verify.")
        if re.fullmatch(rb"smartway-[0-9]+", current):
            require(args.sequence > int(current.split(b"-")[1]), "Refusing an older release")

        new_seq = seq + 1
        target_slot = 1 - active_slot
        require((new_seq - 1) % 2 == target_slot, "Incorrect next OTA slot")
        metadata_index = 1 - active_index
        record = struct.pack("<I", new_seq)
        header = record + b"\xff"*20 + struct.pack("<II", 0, binascii.crc32(record, 0xffffffff))
        backup = Path(f"build/entrance-ota-metadata-before-r{args.sequence}.bin")
        if not backup.exists():
            backup.write_bytes(b"".join(sectors))
        write_verified(dev, APP_SLOTS[target_slot], image)
        print(f"Verified release {args.sequence} in inactive slot at {APP_SLOTS[target_slot]:#x}", flush=True)
        write_verified(dev, OTA_META[metadata_index], header.ljust(SECTOR_SIZE, b"\xff"))
        require(matches(dev, OTA_META[active_index], sectors[active_index]), "Prior OTA boot record changed")
        print(f"Selected release {args.sequence} as a trial, with the previous firmware available for rollback.", flush=True)
    finally:
        try:
            if verified_panel and args.verify:
                dev.hard_reset()
            elif verified_panel:
                boot_log(dev, f"usb-r{args.sequence}")
        finally:
            dev._port.close()

if __name__ == "__main__":
    main()
