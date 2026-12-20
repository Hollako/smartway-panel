"""Read only diagnostic counters and connectivity events from the Gen 1 USB port."""
import argparse
from datetime import datetime
from pathlib import Path
import re
import time
import serial

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("port")
parser.add_argument("--hours", type=float, default=24)
args = parser.parse_args()
if not 0 < args.hours <= 24:
    parser.error("Choose a duration of up to 24 hours")
folder = Path(__file__).resolve().parent / "build"
folder.mkdir(exist_ok=True)
path = folder / f"netdiag-{int(time.time())}.log"
stop = path.with_suffix(".stop")
allowed = re.compile(r"netdiag: |CH390 (?:SPI xfer|started)|PACK ERR|IP_EVENT_ETH_GOT_IP:|ETH link (?:up|down)|App version: +smartway-|Guru Meditation|HA ready|task_wdt:|frame read from module failed")
port = serial.Serial(None, 115200, timeout=1)
port.dtr = port.rts = False
port.port = args.port
port.open()
print(f"Logging to {path}. Create {stop} to stop early.", flush=True)
with port, path.open("x", encoding="utf8", buffering=1) as log:
    def write(message):
        print(datetime.now().isoformat(timespec="seconds"), message, file=log)
    write("USB capture started")
    start = last = time.monotonic()
    try:
        while time.monotonic() - start < args.hours * 3600 and not stop.exists():
            line = re.sub(r"\x1b\[[0-9;]*m", "", port.readline(512).decode(errors="replace")).strip()
            if allowed.search(line) and not re.search(r"password|token|credential|mqtt://|ssid", line, re.I):
                write(line[:300])
                last = time.monotonic()
            if time.monotonic() - last > 20:
                write("No diagnostic messages for 20 seconds")
                last = time.monotonic()
            if log.tell() > 32 * 1024 * 1024:
                write("Size limit reached")
                break
    except (serial.SerialException, OSError):
        write("USB disconnected")
    finally:
        write("USB capture stopped")
