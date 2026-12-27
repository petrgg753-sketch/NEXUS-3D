# NEXUS 3D — Cloud build + terminal flash

This package contains native ESP-IDF source and a GitHub Actions cloud-build workflow. It does NOT contain a compiled, verified firmware binary yet: a cloud build must run first.

## No local compiler installation
The ESP-IDF compiler runs in GitHub Actions' hosted Linux container. No Arduino, ESP-IDF, VS Code or compiler is installed on the Windows PC.

## One-time browser steps (GitHub website only)
1. Create a repository on https://github.com/new (public or private).
2. Upload the contents of this project folder to the repository root using GitHub's web interface. Include the hidden `.github` folder.
3. Open the repository's Actions tab.
4. Select "NEXUS 3D ESP32 firmware" and run workflow if it did not start automatically.
5. Wait for the green success check.
6. Open the completed workflow run, find Artifacts, download `NEXUS_3D_FIRMWARE`, and extract it to `C:\NEXUS_3D_NATIVE\firmware`.

This is a browser-based cloud compile, not a local app installation. GitHub account/repository access is required.

## Important terminal flashing limitation
The firmware can be built in the cloud, but writing it over USB still requires a serial bootloader client. Windows PowerShell alone does not include Espressif's ESP32 ROM flashing protocol. The included `flash_from_terminal.ps1` uses esptool only if Python and the esptool module already exist; it does not install anything. If they are absent, it stops rather than downloading or installing software. Under the strict "no extra programs" rule, a guaranteed terminal-only USB flash is not possible with stock Windows PowerShell.

If Python + esptool already exist, open PowerShell in this folder:
```powershell
Set-ExecutionPolicy -Scope Process Bypass
.\flash_from_terminal.ps1 -Port COM5
```
Replace COM5 with the ESP32 COM port.

## Wiring
nRF24L01+ -> ESP32 DevKit V1:
VCC->3V3 (never 5V), GND->GND, CE->GPIO4, CSN->GPIO5,
SCK->GPIO18, MISO->GPIO19, MOSI->GPIO23, IRQ not connected.

## Wi-Fi
Edit `main/main.cpp` before cloud build:
```cpp
static const char *WIFI_SSID = "YOUR_WIFI";
static const char *WIFI_PASSWORD = "YOUR_PASSWORD";
```
If left blank, firmware starts NEXUS-3D AP / nexus3d-demo at 192.168.4.1.
Change the demo AP password before use.

## What the UI includes
A full-screen Three.js 3D environment with holographic rings, rotating core, floating data columns, orbit drag, zoom and glass HUD panels. Crypto data is fetched from Binance in the browser. Three.js is fetched from jsDelivr. Internet access is needed for those external resources.
RF scan reports coarse nRF24 RPD energy flags over channels 0..125. It does not identify, count, locate, or track arbitrary devices.
