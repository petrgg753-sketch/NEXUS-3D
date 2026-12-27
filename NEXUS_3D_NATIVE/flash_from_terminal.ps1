param(
  [Parameter(Mandatory=$true)][string]$Port,
  [string]$FirmwareDir = "$PSScriptRoot\firmware"
)
$ErrorActionPreference = "Stop"
$boot = Join-Path $FirmwareDir "bootloader.bin"
$part = Join-Path $FirmwareDir "partition-table.bin"
$app = Join-Path $FirmwareDir "nexus_3d.bin"
foreach ($f in @($boot,$part,$app)) {
  if (!(Test-Path $f)) { throw "Missing $f. Extract NEXUS_3D_FIRMWARE.zip into the firmware folder." }
}
$py = Get-Command python -ErrorAction SilentlyContinue
if (!$py) { throw "Python is not installed. To obey your no-extra-programs rule, this script will not install it. A native PowerShell ESP32 ROM flasher is not included." }
$esptool = & python -c "import esptool,sys; print(esptool.__file__)" 2>$null
if ($LASTEXITCODE -ne 0) { throw "esptool Python module is not present. No package was installed. This PC cannot flash from terminal under the no-extra-programs constraint." }
Write-Host "Flashing NEXUS 3D to $Port ..." -ForegroundColor Cyan
python -m esptool --chip esp32 --port $Port --baud 460800 write_flash -z 0x1000 $boot 0x8000 $part 0x10000 $app
if ($LASTEXITCODE -ne 0) { throw "Flash failed." }
Write-Host "Flash completed. Reset ESP32 and open the dashboard IP in Chrome." -ForegroundColor Green
