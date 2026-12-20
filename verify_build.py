"""Verify the complete SM43P build output locally without opening a serial port."""
import hashlib
from pathlib import Path
import sys


def check_panel_runtime(elf):
    """Check the final linked image, including objects supplied by vendor archives."""
    from elftools.elf.elffile import ELFFile

    with elf.open("rb") as stream:
        symbols = {s.name for s in ELFFile(stream).get_section_by_name(".symtab").iter_symbols()
                   if s["st_size"]}
    required = {"panel_start", "panel_start_mqtt", "hub_ico_cache_init", "hub_apply_card",
                "wifi_management_scan_blocking", "board_ethernet_ch390_init",
                "smartway_sensor_task", "smartway_environment_sample", "app_beep_pulse"}
    unexpected = {name for name in symbols if name.startswith((
        "app_rs485", "app_modbus", "app_bus_bridge", "app_health_monitor", "bt_management",
        "hub_build_", "hub_ui_init", "app_ui_start", "wifi_scan_task", "wifi_time_task",
        "gui_task_", "ui_bg_save_temps", "wifi_bemfa_client", "hub_clock_label"))}
    if unexpected or required - symbols:
        raise ValueError(f"Unexpected panel services {sorted(unexpected)}, missing {sorted(required - symbols)}")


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
    if files[0x20000].stem == "smartway_sm43p_g1":
        check_panel_runtime(files[0x20000].with_suffix(".elf"))


if __name__ == "__main__":
    check(Path(sys.argv[1]))
