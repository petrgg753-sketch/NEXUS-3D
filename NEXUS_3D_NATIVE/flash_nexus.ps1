$ErrorActionPreference = "Stop"
Write-Host "NEXUS 3D - ESP-IDF build and flash" -ForegroundColor Cyan
$port = Read-Host "Enter ESP32 COM port (example COM5)"
if ([string]::IsNullOrWhiteSpace($port)) { throw "COM port is required." }
idf.py set-target esp32
if ($LASTEXITCODE -ne 0) { throw "set-target failed" }
idf.py build
if ($LASTEXITCODE -ne 0) { throw "Build failed. Do not flash." }
idf.py -p $port flash monitor
if ($LASTEXITCODE -ne 0) { throw "Flash/monitor failed" }
