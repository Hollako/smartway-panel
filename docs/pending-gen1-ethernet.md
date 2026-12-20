# Pending: Gen 1 CH390 Ethernet stops passing traffic

On the Portworld YC-SM43P ESP32 Gen 1 panel, PoE stays up and Ethernet initially obtains its DHCP address. With Wi-Fi disconnected, the panel can briefly reach Home Assistant, then stops responding to Ethernet pings and reports MQTT offline. USB was left connected for serial logging.

The correlated serial trace showed Ethernet up at 4.4 seconds, DHCP at 5.4 seconds, Home Assistant ready at 11.4 seconds, a CH390 `PACK ERR` at 20.7 seconds, and MQTT timing out at 23.3 seconds. No Ethernet link-down event accompanied the failure. SmartWay starts MQTT and receives the Home Assistant layout before the failure. Whether that traffic triggers the driver fault remains unconfirmed.

Removing the vendor driver's persistent low-memory pause, lowering the SPI clock to 8 MHz, switching receive handling to polling, and leaving the Wi-Fi radio off at boot did not resolve the failure in panel trials through v1.0.80. The v1.0.80 trace also reported a CH390 TXPLL write failure.

The v1.0.81 development build reserves dedicated SPI DMA buffers at startup, following the [Portworld Gen 2 driver](https://github.com/portworld-solu/YC-SM43P-ESP32-02/blob/main/components/board_bsp/src/board_ethernet_ch390.c) while keeping the Gen 1 SPI framing and wiring. The build passed. The firmware has not been flashed to the panel or staged for Home Assistant OTA.

Next test: flash the trial over USB, leave Wi-Fi disconnected, and monitor serial, Ethernet ping and MQTT through the 90-second trial window. If the drop persists, compare a run with MQTT disabled to one with normal startup traffic, and trace SPI transfer and I/O expander chip-select return codes.
