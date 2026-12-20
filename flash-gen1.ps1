param([switch]$CheckImage)

$ErrorActionPreference = 'Stop'
$version = 'v1.0.84'
$fileName = "smartway-sm43p-gen1-$version-usb.bin"
$image = Join-Path $PSScriptRoot $fileName
if (!(Test-Path -LiteralPath $image -PathType Leaf)) {
    $image = Join-Path $PSScriptRoot "build\$fileName"
}
$checksum = "$image.sha256"
if (!(Test-Path -LiteralPath $image -PathType Leaf)) {
    throw "Missing installer image: $image"
}
if (!(Test-Path -LiteralPath $checksum -PathType Leaf)) {
    throw "Missing installer checksum: $checksum. See the README for the build steps."
}
$expectedHash = (Get-Content -LiteralPath $checksum -Raw).Trim()
if ($expectedHash -notmatch '^[0-9A-Fa-f]{64}$' -or
    (Get-FileHash -LiteralPath $image -Algorithm SHA256).Hash -ne $expectedHash) {
    throw 'The installer image failed its SHA-256 check.'
}
if ($CheckImage) {
    Write-Host "Verified SmartWay $version USB image."
    return
}

$python = 'C:\Espressif\tools\python\v5.5.3\venv\Scripts\python.exe'
if (!(Test-Path -LiteralPath $python -PathType Leaf)) {
    $launcher = Get-Command py.exe -ErrorAction SilentlyContinue
    if (!$launcher) {
        throw 'Install Python for Windows with the Python launcher, then run: py -m pip install esptool==4.14.0'
    }
    $python = $launcher.Source
}
& $python -m pip show esptool *> $null
if ($LASTEXITCODE -ne 0) {
    throw 'Install the flasher dependency first: py -m pip install esptool==4.14.0'
}

$ports = @([System.IO.Ports.SerialPort]::GetPortNames() | Sort-Object)
if ($ports.Count -eq 0) {
    throw 'No COM ports found. Connect the panel with a data-capable USB cable and try again.'
}

Write-Host "SmartWay $version USB installer for YC-SM43P Gen 1"
for ($i = 0; $i -lt $ports.Count; $i++) {
    Write-Host "  $($i + 1). $($ports[$i])"
}
$selection = 0
$answer = Read-Host 'Choose a port number or press Enter to cancel'
if (!$answer) { return }
if (![int]::TryParse($answer, [ref]$selection) -or $selection -lt 1 -or $selection -gt $ports.Count) {
    throw 'Invalid port selection.'
}
$port = $ports[$selection - 1]

Write-Host "This overwrites the existing firmware and settings on $port."
if ((Read-Host "Confirm this is a YC-SM43P Gen 1 on ${port}. Type INSTALL to proceed") -cne 'INSTALL') {
    Write-Host 'Cancelled.'
    return
}

$device = & $python -m esptool --chip esp32s3 --port $port flash_id
$probeExit = $LASTEXITCODE
$device | Write-Host
if ($probeExit -ne 0 -or ($device -join "`n") -notmatch '(?im)^Detected flash size:\s*16MB\s*$') {
    throw 'Could not verify an ESP32-S3 with 16 MB flash on the selected port.'
}

& $python -m esptool --chip esp32s3 --port $port --baud 460800 write_flash 0x0 $image
if ($LASTEXITCODE -ne 0) {
    throw "Flash failed on $port. Check the USB cable and close any app using the port before retrying."
}
Write-Host "SmartWay $version installed and verified on $port. The panel should reboot into setup."
