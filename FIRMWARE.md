# Portworld SM43P touchscreen

SmartWay ESP32 Panel runs a local LVGL dashboard on the Portworld YC-SM43P and uses Home Assistant for configuration, entity state, and commands. Use the Gen 1 build on the identified development panel.

- [Development history](CHANGELOG.md) covers board bring-up, the Home Assistant App and integration, widgets, display settings, and firmware releases.
- [Release 44 Windows build handoff](docs/release-44/README.md) includes the pinned SDK, toolchain, configuration, dependency lock, and commands for a new PC.
- [Home Assistant setup](README.md) covers installing the Marketplace integration.
- [Panel editor notes](PANEL-EDITOR.md) cover the configuration model and future work.

The vendor checkout, device backups, firmware binaries, and OTA private signing key are kept outside Git. The repository includes the firmware source, build and release tools, Home Assistant components, assets, and OTA verification keys.

## First-time USB install on a Gen 1 panel

Use the Windows flasher for a **YC-SM43P Gen 1 with 16 MB flash**. The merged image installs SmartWay v1.0.83 and overwrites the existing firmware and settings. Save a flash backup first if you need to restore the original software.

### Download and flash on another Windows PC

Save these three v1.0.83 files in the same folder.

- [USB firmware image](https://raw.githubusercontent.com/Hollako/smartway-panel/firmware-downloads/v1.0.83/smartway-sm43p-gen1-v1.0.83-usb.bin)
- [SHA-256 checksum](https://raw.githubusercontent.com/Hollako/smartway-panel/firmware-downloads/v1.0.83/smartway-sm43p-gen1-v1.0.83-usb.bin.sha256)
- [PowerShell flasher](https://raw.githubusercontent.com/Hollako/smartway-panel/firmware-downloads/v1.0.83/flash-gen1.ps1)

The [v1.0.60 installer](https://github.com/Hollako/smartway-panel/tree/firmware-downloads/v1.0.60) is also available.

Install Python for Windows with the `py` launcher, then open PowerShell in that folder. Unblock the downloaded script after reviewing it.

```powershell
py -m pip install esptool==4.14.0
Unblock-File -LiteralPath .\flash-gen1.ps1
```

1. Connect the panel to the PC with a USB data cable. Close any app using the COM port.
2. Run the flasher in PowerShell.

   ```powershell
   .\flash-gen1.ps1
   ```

3. Enter the number next to your panel's COM port, then type `INSTALL`. If you're unsure which port belongs to the panel, watch **Ports (COM & LPT)** in Device Manager while reconnecting the cable.
4. Wait for `Hash of data verified` and for the panel to reboot into SmartWay setup. Enter its Wi-Fi and MQTT settings. Use **SmartWay Panel → Firmware** in Home Assistant for later updates.

### Prepare the USB image from source

The merged image and its checksum are generated locally under `build\`. Set up the Gen 1 build as described below, then run these commands from the project folder. Set the release sequence and version for your build before publishing. The values below correspond to the v1.0.83 release.

```powershell
$version = 'v1.0.81'
.\build-windows.ps1 -Target setup -ReleaseSequence 84
$python = 'C:\Espressif\tools\python\v5.5.3\venv\Scripts\python.exe'
$output = 'C:\esp\sm43g1setup\build'
$image = Join-Path $PWD "build\smartway-sm43p-gen1-$version-usb.bin"
New-Item -ItemType Directory -Force (Split-Path $image) | Out-Null
& $python -m esptool --chip esp32s3 merge_bin --output $image `
    0x0 "$output\bootloader\bootloader.bin" `
    0x8000 "$output\partition_table\partition-table.bin" `
    0xf000 "$output\ota_data_initial.bin" `
    0x20000 "$output\smartway_sm43p_g1.bin" `
    0xa20000 "$output\storage.bin"
if ($LASTEXITCODE -ne 0) { throw 'USB image merge failed.' }
(Get-FileHash -LiteralPath $image -Algorithm SHA256).Hash | Set-Content -LiteralPath "$image.sha256" -Encoding ascii
```

## Publish firmware updates

For existing panels, integration 0.33.0 and later automatically downloads the verified package. Use **Firmware → Check for updates → Update Panel**.

For a new build, use the firmware sequence from the build when running `sign_release.py --binary ... --sequence ... --output build/smartway-release`. The signing tool reads the existing OTA key from the ignored local path `release-keys/smartway-ota.pem`. Publish the hash-named binary and `release.json` under `v1.0.<sequence minus one>/ota/` on the `firmware-downloads` branch. Copy the same signed manifest to `latest.json` at the branch root in the same commit or after the binary is available. Never reuse a sequence for different firmware.

For an offline installation, place the binary first and then `release.json` in Home Assistant's `config/smartway_esp32_panel_releases/` directory. **Check for updates** also revalidates this local cache.

For a new USB installer, add a version directory to the `firmware-downloads` branch containing the merged image, checksum and matching flasher. Run the flasher with `-CheckImage` before publishing. Integration releases are managed separately under GitHub Releases.

## Development panel identification (COM3, 2026-12-14)

Use the Gen 1 wiring profile for this panel. The factory startup log reports:

    CH390 OK (SPI host=2, INT=6, CS=expander P0.5, RST=expander P0.7, dma=auto max_xfer=2048, deferred start))
    CH390 started
    backlight LEDC GPIO4 5000Hz (start 0%)

This matches https://github.com/portworld-solu/YC-SM43P-ESP32-S3-01.git at d0348b59e977b9518322c26294f5607b53dba442 (vendor/gen1), config/sdkconfig.board.395hsd.defaults and components/board_bsp/src/board_ethernet_ch390.c. Gen 2 docs/BOARD_YC_S3_02_ADAPT.md specifies reversed CH390 CS and INT. Use Ethernet wiring as the discriminator. Exact PCB silkscreen and second panel remain unverified.

**Do not flash the existing Gen 2 builds on COM3.** prepare.py and build-windows.ps1 use the Gen 1 checkout. The local, ignored vendor/factory-COM3.bin is a 16 MiB readback (SHA256 11eb27932023a09763dda5a99b470e4ca5b059bf05d333d7411c040da0c5288c). Keep it private. The supplier archive differs from the installed bootloader, application, OTA metadata and storage. Recovery has not been tested.

## Gen 1 SmartWay build

From this directory in PowerShell, with the pinned SDK in vendor/gen1 and a fresh destination:

    C:\Espressif\tools\python\python.exe prepare.py entrance C:\esp\sm43g1setup
    .\build-windows.ps1 -Target setup

The Gen 1 upstream settings page references two missing APIs. gen1_compat.py supplies Wi-Fi stop and marks the absent vendor HA client as disabled. The SmartWay client uses ESP-MQTT directly. Settings, logo and the OTA handler are part of smartway_sm43p_g1.bin. Only use this app for Gen 1 SmartWay OTA.

USB command for this specific development panel after a successful build:

    C:\Espressif\tools\python\v5.5.3\venv\Scripts\python.exe flash_development.py setup

The installer verifies the saved image, COM3 identity and unchanged factory slot, partition map and SPIFFS. It installs the app in OTA_1 at 0x520000 and the rollback bootloader at 0x0. It activates OTA_1 using the second OTA metadata sector at 0x10000. NVS and the original app at 0x20000 are left intact. A subsequent OTA can overwrite the original slot. The factory command only reselects the intact original slot and restores the original bootloader. It does not erase settings or restore changed partitions. Keep the full backup private.

## Factory evidence

COM3 appeared after connection, USB 303A:1001 MI_00. Serial 115200 reported ST7701, silicon v0.2 and app 9ad099a-dirty. Silicon revision does not identify PCB generation.

https://drive.google.com/file/d/108tmpMj-vmlSUye2ZdPahMZeJnj_ddfQ/view
Downloaded vendor/factory.archive SHA256 1A17DF0CCB85DB43ED973C150E839E6B0CA5DAEA8B85A1EB15164D05F9A80E69. Folder 43p-esp32 firmware-v1 contains five binaries, no Windows tool. App header lvgl_customer_sdk 9ad099a-dirty IDF v5.5.3. No independent checksum or confirmed generation. Use the panel-specific readback for recovery.

Decoded partition-table.bin agrees with candidate partitions.csv (16 MiB flash defaults). Addresses below are partition starts, not a verified recovery recipe.

| Name | Start | Size |
|---|---|---|
| nvs | 0x9000 | 0x6000 |
| otadata | 0xf000 | 0x2000 |
| phy_init | 0x11000 | 0x1000 |
| ota_0 | 0x20000 | 5 MiB |
| ota_1 | 0x520000 | 5 MiB |
| storage | 0xa20000 | 5 MiB |

Confirm bootloader and partition-table offsets separately. Keep the second panel untouched.

## Early direct-MQTT prototype (historical)

The steps in this section document the earlier direct-keypad prototype. Use the Home Assistant guide above for the current firmware.

The prototype uses the Gen 1 display, touch and Wi-Fi services with an LVGL overlay. Its MQTT client uses FreeRTOS queues between network tasks and LVGL.

### First boot

Tap Scan to select a nearby Wi-Fi network or enter a name manually. The keyboard icon hides the keyboard. Tap the field to show it again. The HA host, broker and port start with a numeric pad. Use abc for hostnames. Use the on-screen keyboard to enter the Wi-Fi SSID and password, panel ID, Home Assistant host, MQTT host, port, username and password. Leave Wi-Fi blank to try credentials already saved by this SDK. Factory credentials may not carry over. Use a hostname or IPv4 address without a URL scheme or port. The HA host supplies the default broker address. The prototype uses MQTT exclusively and makes no HA HTTP API calls. Choose entrance as the panel ID. The current one-light firmware uses the keypad topics below regardless of panel ID. Save restarts the panel. Reopen Settings to correct entries.

Credentials are saved in device NVS without added encryption. Use a trusted isolated LAN and a dedicated MQTT account with subscribe access to Salon_KP2/stat/POWER2 and Salon_KP2/tele/LWT, and publish access to Salon_KP2/cmnd/POWER2. No credentials are required at build time. Never commit device dumps.

### Local OTA

Requires a first wired installation of our bootloader with rollback enabled, partition table, application, OTA metadata and SPIFFS after recovery clearance. The factory update capability is unverified. Do not upload our binaries to the factory UI.

1. Build the same project with the same partition layout and compatible SPIFFS. Use only the app binary smartway_sm43p_g1.bin. Obtain a trusted SHA-256 with Get-FileHash.
2. Tap Firmware update on a trusted LAN. Use the displayed Wi-Fi address on port 8080 and temporary panel code. The upload window lasts five minutes. No permanent web listener is needed.
3. Compare all 64 SHA-256 digits on the screen against the trusted local file before choosing Install and restart. Close on any mismatch. This is local HTTP with physical confirmation, without cryptographic publisher authentication. Do not expose port 8080 to the internet.
4. The candidate is staged in the inactive OTA slot. Confirm Keep firmware within 90 seconds of the trial screen or choose Revert. Bootloader rollback needs a previous valid image. Check these paths on development hardware including interruption, bad input, and timeout before deployment. OTA does not update partitions, bootloader or SPIFFS.

### Direct light control

The current build uses the existing MQTT broker and Tasmota FullTopic %topic%/%prefix%/. It needs no HA helper or automation. HA can still control the same light via its existing Tasmota integration. There is no direct HA web connection, so its HTTP port may change independently.

The Entrance panel sends explicit ON or OFF to Salon_KP2/cmnd/POWER2 with QoS 0 and retain disabled. Only fresh ON/OFF feedback on Salon_KP2/stat/POWER2 enables the button. The panel ignores retained power values, observes Salon_KP2/tele/LWT, and sends an empty query at connection and every 20 seconds. Missing feedback expires after 45 seconds. A touch expires after 750 ms or a connection change. The label, device and relay are currently defined in firmware/panel.h.

Test on site by comparing the panel and HA while pressing the keypad, then test one panel tap. Check that only the intended light changes. Disconnect Wi-Fi, attempt a tap while offline and verify that reconnecting only queries state.

## Windows build record

ESP-IDF v5.5.3 (2c211b236707889e8400c4dc5644dd5c4ee071e0) installed with Espressif EIM CLI 0.23.4. Use the following commands from this repository in PowerShell after preparing the project directories as described above. Run idf.py set-target esp32s3 once in each new tree using the ESP-IDF shell.

    .\build-windows.ps1 -Target demo
    .\build-windows.ps1 -Target setup

The targets use C:\esp\sm43g1demo and C:\esp\sm43g1setup respectively. These are snapshots. Refresh the prototype headers in the setup tree after editing firmware sources. Outputs stay in each tree's build directory. The script only builds and verifies files. It never opens a serial port.

Smart App Control blocked xtensa-esp-elf-ranlib.exe during the original build (error 4551, Code Integrity event 3077). The Windows CMake include uses the installed GNU archiver's symbol index operation for both the application and bootloader. See [GNU ranlib](https://sourceware.org/binutils/docs/binutils/ranlib.html). The change is local to these projects and leaves Windows policies and the installed toolchain intact. The blocked libdep.dll was not required by the demo.

Resolved dependencies include LVGL 8.4.0, esp_lvgl_port 2.9.3, ST7701 2.0.3 and GT911 1.2.2. The verifier checks the five output sizes and offsets, the bootloader and application image digests and the recorded factory partition table hash. This does not verify PCB compatibility. Local build logs from this run are vendor/g1demo.log and vendor/g1setup.log.

Generated demo build/flash_args lists bootloader 0x0, partition table 0x8000, OTA metadata 0xf000, app 0x20000, storage 0xa20000, DIO 80 MHz 16 MiB. Demo and archive partition tables match byte for byte (SHA256 268864C94407E4CFECEB9FA16C144B23F236A6B47C3071349146884BDFFD486E). These are candidate demo offsets only. The SmartWay USB installer uses the alternative offsets documented above.

## SmartWay startup and preview

Open preview.html locally to try the simulated Entrance button and unavailable state. The side-by-side preview uses browser fonts. The firmware uses Montserrat and LVGL symbols. It presents the supplied SmartWay Systems PNG for at least four seconds. Initial setup and OTA confirmation do not require network access. A configured panel waits for Wi-Fi and a fresh relay state before revealing the dashboard. Continue offline opens the dashboard with unavailable controls so Settings is still accessible. The firmware keeps the RGB565 pixels in the app image so future logo changes can ship with an app update. prepare.py invokes encode-logo.ps1 to generate the pixel header in the external setup tree.

## First SmartWay installation, 2026-12-14

Only SmartWay was installed. Application SHA-256 30ad6a4f8bf6675245e01ba35b49c12a9eedb97bc8350f2cc9e932e431e9dcbd. All three writes passed readback checks. The serial log in vendor/gen1-setup-boot.log confirmed smartway_sm43p_g1 booted from OTA_1, registered GT911, started CH390, initialized the AHT20, opened setup step 1 and obtained 172.16.0.34. Two pings succeeded. Physical display and touch behavior, HA traffic and OTA remain unverified.
