# SmartWay Release 44 Windows build handoff

Release 44 is the Gen 1 ESP32-S3 application `smartway_sm43p_g1` with embedded version `smartway-44`. The original build used SmartWay firmware commit `d6ea514717e0ab2f44b7613a9f836d9179184c25`. These instructions end at the unsigned ESP-IDF application binary.

## Portworld SDK

Use [Portworld YC-SM43P-ESP32-S3-01](https://github.com/portworld-solu/YC-SM43P-ESP32-S3-01.git) at [d0348b59e977b9518322c26294f5607b53dba442](https://github.com/portworld-solu/YC-SM43P-ESP32-S3-01/commit/d0348b59e977b9518322c26294f5607b53dba442). Both the original `vendor/gen1` checkout and the Release 44 build tree point to this commit. The vendor checkout had no tracked changes or untracked files and has no submodules. A fresh clone from the original URL fetched that commit successfully. The build-tree changes are produced by SmartWay's preparation scripts.

## Install and activate ESP-IDF

The original PC used Windows x64, Git for Windows and the WinGet package `Espressif.EIM-CLI` at **0.23.4**. EIM installed **ESP-IDF v5.5.3** at `C:\esp\v5.5.3\esp-idf`, revision `2c211b236707889e8400c4dc5644dd5c4ee071e0`, with recursive submodules. It installed tools under `C:\Espressif\tools` and cached their downloads under `C:\Espressif\dist`. You can use the versioned Windows x64 CLI executable if the pinned WinGet version is unavailable. [EIM 0.23.4 downloads](https://github.com/espressif/idf-im-ui/releases/tag/v0.23.4) · [Espressif download portal](https://dl.espressif.com/dl/eim/) · [ESP-IDF v5.5.3](https://github.com/espressif/esp-idf/releases/tag/v5.5.3)

| Component | Release 44 environment |
|---|---|
| Python | 3.11.15 x64, both the base executable and EIM virtual environment |
| Xtensa toolchain | Espressif GCC 14.2.0, package `esp-14.2.0_20251107` |
| CMake / Ninja / ccache | 3.30.2 / 1.12.1 / 4.12.1 |
| Python build tools | esptool 4.14.0, IDF Component Manager 2.5.3, ESP-IDF Kconfig 2.6.0 |
| Shell and source control | PowerShell 7.6.9 (`pwsh`), Git for Windows 2.56.1.windows.2 as recorded on the source PC |

The [saved EIM configuration](eim_config.toml) records the original installation options. Its prerequisite override says `python313`, while both Python executables actually used report 3.11.15. On the new PC, use Python 3.11 x64 and check the resulting IDF virtual environment before building. The command below requests the observed Python series if EIM needs to install Python. The [Python package inventory](python-packages.txt) records the installed environment. [EIM CLI options](https://docs.espressif.com/projects/idf-im-ui/en/latest/cli_commands.html)

Run the following from the SmartWay checkout containing this handoff, in PowerShell 7. Install Git for Windows in `C:\Program Files\Git` and make sure `git` and `pwsh` are available on PATH.

```powershell
winget install --id Espressif.EIM-CLI --exact --version 0.23.4
eim --version
$installConfig = (Resolve-Path .\docs\release-44\eim_config.toml).Path
eim install --config $installConfig --python-version-override python311 --config-file-save-path "$env:TEMP\smartway-r44-eim.toml"

$env:Path = "C:\Program Files\Git\cmd;$env:Path"
. C:\Espressif\tools\Microsoft.v5.5.3.PowerShell_profile.ps1
idf.py --version
& "$env:IDF_PYTHON_ENV_PATH\Scripts\python.exe" --version
git -C C:\esp\v5.5.3\esp-idf rev-parse HEAD
```

## Prepare and build Release 44

Use a fresh `C:\esp\sm43g1setup` path with no spaces. `prepare.py` clones the local Portworld checkout, pins the commit, applies `gen1_compat.py`, copies the SmartWay headers and pre-generated bold fonts, and generates the RGB565 logo header from the checked-in PNG using PowerShell and System.Drawing. Node, the font converter, and the original font download are unnecessary for this build.

```powershell
git clone https://github.com/portworld-solu/YC-SM43P-ESP32-S3-01.git vendor/gen1
git -C vendor/gen1 checkout --detach d0348b59e977b9518322c26294f5607b53dba442

$project = 'C:\esp\sm43g1setup'
& C:\Espressif\tools\python\python.exe prepare.py entrance $project
if ($LASTEXITCODE) { throw 'Project preparation failed.' }

Copy-Item .\docs\release-44\sdkconfig.release44 "$project\sdkconfig"
Copy-Item .\docs\release-44\sdkconfig.defaults.release44 "$project\sdkconfig.defaults"
Copy-Item .\docs\release-44\dependencies.lock "$project\dependencies.lock"

$env:IDF_TARGET = 'esp32s3'
.\build-windows.ps1 -Target setup -ReleaseSequence 44
Get-FileHash "$project\build\smartway_sm43p_g1.bin" -Algorithm SHA256
```

The actual Release 44 build refreshed the dashboard, widget style, and bold-font sources in the existing Gen 1 tree, then ran the same `build-windows.ps1 -Target setup -ReleaseSequence 44` command. A fresh preparation check reproduced the modified source files and generated logo. The prepared `sdkconfig.defaults` differed because current `prepare.py` explicitly adds the PSRAM XIP option. The existing build tree already enabled it in its effective `sdkconfig`. The copies above preserve both files as used. The [dependency lock](dependencies.lock) records all ten managed components, including LVGL 8.4.0 and esp_lvgl_port 2.9.3. The SDK's CMake scripts pin LVGL and apply its esp_lvgl_port compatibility patch. Keep the captured configuration in place for the first build.

`build-windows.ps1` activates the EIM profile, copies [windows-archive.cmake](../../windows-archive.cmake), calls `idf.py -D CMAKE_PROJECT_INCLUDE=C:/esp/sm43g1setup/windows-archive.cmake -D PROJECT_VER=smartway-44 reconfigure`, runs `idf.py build`, and runs [verify_build.py](../../verify_build.py). The CMake include uses GNU `ar s` to create the archive index for the application and bootloader. This worked around Windows Smart App Control blocking `xtensa-esp-elf-ranlib.exe` with error 4551 and Code Integrity event 3077. It requires no change to Windows security policy.

The expected output is `C:\esp\sm43g1setup\build\smartway_sm43p_g1.bin`. The original Release 44 artifact is also saved locally as `build\smartway-entrance-ota-r44.bin` in the source workstation checkout. It is **2,809,552 bytes** and its SHA-256 is `a0cf5a238dcb5eb50b4c3a9d148401d5a4701de2cd422110be097e200a9ea66a`. Use that hash to identify the original artifact. Build timestamps or paths can change the output of a fresh build.

## Source PC caches and required local inputs

- The large archives are already on the original PC under `C:\Espressif\dist`. The twelve tool archives total 1,725,910,455 bytes. [espressif-cache.sha256](espressif-cache.sha256) records their measured SHA-256 values and those of the three matching component ZIPs found under `C:\Espressif\tools\components`. Paths in the checksum file are relative to `C:\Espressif`.
- The original ESP-IDF source and submodules are installed at `C:\esp\v5.5.3\esp-idf`. Expanded managed component sources are available at `C:\esp\sm43g1setup\managed_components`. The registry versions and component hashes are in the lockfile. The existing tool and component caches are partial inputs for offline setup. Use EIM and the component registry on a connected PC to obtain the remaining inputs.
- The clean Portworld checkout and the EIM installation supply the external build inputs. The effective project config, saved defaults, lockfile, SmartWay logo, bold font sources, and OTA **public** verification key are in this repository. Device credentials and the original private signing key are unnecessary for building.

The original OTA private signing key remains on the source PC. Its derived public key matches both checked-in verification keys and verifies the saved Release 44 signature. The handoff contains no private key or signed release material.
