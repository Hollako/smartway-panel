# Pending: Gen 1 CH390 Ethernet stops passing traffic

On the Portworld YC-SM43P ESP32 Gen 1 panel, PoE stays up and Ethernet initially obtains its DHCP address. With Wi-Fi disconnected, the panel can briefly reach Home Assistant, then stops responding to Ethernet pings and reports MQTT offline. USB was left connected for serial logging.

The correlated serial trace showed Ethernet up at 4.4 seconds, DHCP at 5.4 seconds, Home Assistant ready at 11.4 seconds, a CH390 `PACK ERR` at 20.7 seconds, and MQTT timing out at 23.3 seconds. No Ethernet link-down event accompanied the failure. SmartWay starts MQTT and receives the Home Assistant layout before the failure. Whether that traffic triggers the driver fault remains unconfirmed.

Removing the vendor driver's persistent low-memory pause, lowering the SPI clock to 8 MHz, switching receive handling to polling, and leaving the Wi-Fi radio off at boot did not resolve the failure in panel trials through v1.0.80. The v1.0.80 trace also reported a CH390 TXPLL write failure.

The v1.0.81 development build reserves dedicated SPI DMA buffers at startup, following the [Portworld Gen 2 driver](https://github.com/portworld-solu/YC-SM43P-ESP32-02/blob/main/components/board_bsp/src/board_ethernet_ch390.c) while keeping the Gen 1 SPI framing and wiring.

## USB results for v1.0.81 (sequence 82)

Both instrumented trials used the inactive OTA slot, the same Ethernet connection and one ping per second. The previous valid image was v1.0.76. The panel reported Wi-Fi stopped throughout both trials.

| Run | Observations since reset |
|---|---|
| v1.0.76 baseline | DHCP at 5.3 s. Four of 49 pings answered. Wi-Fi radio started. MQTT timed out at 26.9 s. |
| v1.0.81 | DHCP at 5.4 s, MQTT connected at 7.1 s, sustained ping loss from 9.4 s, HA ready at 11.3 s, MQTT timeout at 22.9 s. Only four of the first 90 pings answered. About 49 KB of internal DMA heap remained free. No SPI, chip-select or lock errors appeared in the captured trace. Trial timed out at 96.9 s. |
| v1.0.81 with MQTT delayed 45 s | 35 replies in the first 36 probes. Sustained loss began at 41.5 s. MQTT started at 52.1 s and timed out. From 41.7 to 95.9 s the CH390 frame-read count grew from 309 to 759, with no observed receive overflow. The comparison deliberately rolled back at 96.9 s. Serial confirmed v1.0.76 booted again. |

The failure can precede MQTT. The frame counts include unrelated network traffic. They do not establish that the panel received the ping requests or that its replies reached the wire. The vendor link helper briefly reported false at 27.5 and 52.8 s without a recorded link-down event. It includes the driver's software pause flag.

## ARP and ICMP trace

The v1.0.81 diagnostic logged Ethernet headers after successful SPI frame reads and writes. Windows sent one ping per second and periodic SendARP requests. Windows denied access to PktMon, so the PC observations are API results. The PC used Wi-Fi and the panel used Ethernet only.

The first nine pings succeeded. The first loss was at 14.8 s. Between 15 and 90 s, Windows received zero of 75 replies. The serial log showed 68 matching request and reply sequence pairs for that PC, including sequence 275 at 15.4 s. The reply used the PC's destination MAC. ARP requests and corresponding reply writes continued, and Windows kept resolving the same panel MAC. MQTT started at 52.1 s. A frame-read error at 86.8 s came much later than the first loss. USB readback confirmed rollback to v1.0.76.

An SPI write records submission to the CH390 TX buffer. Verify the following length writes, TX request, completion and error bits for each frame and compare with a mirrored switch-port capture. This will distinguish controller transmission problems from downstream loss.

## CH390 transmit register trials

With normal RS485 coexistence the first 36 pings succeeded. At 41.454 s the driver wrote ICMP reply 421 into the TX buffer. At 41.457 s the pause guard rejected TXPLH (0x7D), then an ISR write at 41.469 s. PACK ERR and a failed frame read followed at 41.502–41.503 s. The first missed ping coincided with this interrupted transaction. The MAC log level suppressed the detailed register samples in this run.

With the RS485 pause callbacks temporarily bypassed and register logging visible, Windows received 61 of 92 replies before reboot (one ping per second, 750 ms timeout). Loss was intermittent. No pause rejection or PACK ERR appeared. All 460 successful register probes across traffic types showed matching lengths, TCR 00, NSR 44/45/48/49 hex and both transmit status registers zero. The final overflow count was zero. The two trials suggest a transaction race but bypassing the pause alone did not eliminate loss. Boot logs confirmed automatic return to smartway-77 (v1.0.76).

Next, serialize pauses at transaction boundaries and compare ICMP sequences on a mirrored Ethernet port and the PC. Register completion alone cannot confirm delivery. Local logs are build/tx81-usb-r82-1797779488.log and build/tx81-usb-r82-1797779664.log.

## Synchronized frame trial

The Gen 1 preparation step now wraps the single MAC's transmit and receive operations, individual SPI callbacks and RS485 bursts with one recursive mutex. This lets a burst wait for a frame to finish and allows the MAC to call SPI while holding the mutex. RS485 no longer toggles the Ethernet pause flag. The diagnostic retained TX register tracing and forced rollback. These diagnostics are absent from the production patch.

On COM3, v1.0.81 received a different DHCP address with the same MAC. Wi-Fi stayed off. Windows received 92/92 ping replies at one-second intervals with a 750 ms timeout through 96.7 s. MQTT connected at 52.2 s and layout_fresh was 1 at 52.8 s. All 403 TX probes succeeded with matching lengths, cleared TXREQ and zero TSRA/TSRB. No pause rejection, PACK ERR or RX overflow was logged.

The diagnostic deliberately passed false to update_trial_check. The timeout message at 97 s therefore reflects forced rollback. The original v1.0.76 booted at 98.1 s. Exclude reboot and subsequent traffic from the trial. The DHCP address and background traffic changed between runs. Repeat for longer with normal MQTT startup and no register tracing before concluding the intermittent loss is resolved. Local log: build/tx81-usb-r82-1797794056.log.

After the five reboot misses the original firmware answered five pings and missed the remaining 18. PACK ERR returned at 123 s. The combined 97/120 includes both firmware versions and the reboot.

## Permanent USB installation and 15-minute test

Patched v1.0.81 (smartway-82) in slot 1 matched the verified image on readback and was marked valid. Local build/smartway-v1.0.81-sync.bin SHA-256 is 6c569119347ddf80fdd06a703a3d1fbc5ca26c10d6b446b815f3122adbca84c1. Normal MQTT startup, no forced rollback or register tracing. Ethernet obtained a DHCP lease with no Wi-Fi start observed. HA ready at 11.3 s, OTA accepted at 12.3 s.

Windows over Wi-Fi received 846/904 replies (750 ms timeout, 6.42% loss). The longest streak was 17 misses at 501.8–517.7 s. No logged PACK ERR, Ethernet link loss or spontaneous reboot. The shorter gateway control started after the worst burst and received 288/290. Serial output does not continuously verify MQTT health. An AHT20 calibration status read failed during startup.

After USB verification and restart, the same firmware reconnected to HA at 11.3 s. Only 1/5 initial pings succeeded. A later simultaneous run with a 1500 ms timeout received 30/30 each from the gateway and panel. Intermittent loss remains unresolved. Compare wired and mirrored traffic during a burst. Local logs are build/perm81-usb-r82-1797794352.log and build/perm81-gateway.log.
## Temporary on-panel logger (sequence 83)

After preparing the Gen 1 panel tree, run `python instrument_gen1.py <prepared-directory>` once before building. This is opt-in. A fresh preparation omits the logger. The installed diagnostic uses normal MQTT startup and OTA validation. Use a sequence greater than 83 for the next standard update.

The separate task outputs cumulative counters every five seconds over USB at 115200 baud. Run `python capture_gen1.py COM3 --hours 24` with pyserial to save filtered logs locally. Close other COM3 users first. Create the printed .stop file to release USB early. The capture also ends on disconnect, duration or size limit. No log is stored on panel flash.

Compare poll and frame deltas, SPI and frame errors, ICMP requests/reply submissions, MQTT connection generation (odd when connected), and ages in seconds since MQTT data, layout application, UI and sender activity. A successful publish call does not prove broker delivery.

Initial trace build/diag83-usb-r83-1797796545.log showed 623/625 Windows replies, one MQTT session and no observed SPI errors or RX overflow. The last sample before capture ended counted 623 echo requests and 623 reply submissions. No sustained outage reproduced.
