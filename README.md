# M5Knife

**Current approved firmware: v0.8.23-dev (1 December 2026)**

M5Knife is a standalone multi-tool firmware for the **M5Stack Cardputer Adv**. It uses a nine-icon, keyboard-driven launcher, with the **G0** key returning to the launcher (subject to safe USB mass-storage shutdown and unsaved-edit prompts).

## Documentation

- **[Complete v0.8.23 user manual](docs/MANUAL-v0.8.23.md):** installation, all tools and keyboard shortcuts, SD/USB safety, Wi-Fi, HTTP, connection logging/history, configuration and troubleshooting.
- [Changelog](CHANGELOG.md) and [archived v0.7.0 manual](docs/README-v0.7.0.md).
- [GitHub Actions builds](https://github.com/ReconditeBox/M5Knife/actions): clean firmware builds and downloadable artifacts.

> **Version display note:** The approved v0.8.23 firmware still shows **v0.8.18** in its small top header due to a cosmetic hard-coded label. **About** and **Status** report the actual **0.8.23-dev** firmware constant. See the manual's known-issues section.

## Features

- **Files:** SD card browser, small text-file viewer/editor, file operations, and guarded FAT32 formatting.
- **USB Storage:** present the microSD card as a USB Mass Storage device to a PC, with safe-eject handling.
- **Wi-Fi:** network scanner, saved credentials, automatic reconnection/failover among saved networks, and a Wi-Fi analyser.
- **Network:** network information, DNS, ping, LAN/TCP port scanning, HTTP file server/hotspot, and the Connection Logger.
- **Bluetooth:** BLE scanner, read-only advanced BLE/GATT explorer, and BLE HID keyboard.
- **Infrared:** manual NEC transmission and saved NEC/Samsung remote profiles.
- **Settings, Status and About:** configuration, brightness, clock, battery information, firmware details and GitHub QR.

### Connection Logger and History Viewer

Open **Network → Connection Logger** to monitor Wi-Fi and internet connectivity. The internet check runs every **3 seconds**; Wi-Fi disconnect/reconnect events are also captured between checks. State changes and hourly heartbeats are recorded to separate, timestamped `CONNECT_*.CSV` files on the SD card.

Start the HTTP File Server and open **Connection History** in the browser for day-by-day Wi-Fi and internet timelines, 3-hour zoom panels, clickable outage details and CSV summaries. Green means reachable, red means unavailable and grey means not reliably monitored. Individual internet test failures do not prove that every internet service is unreachable.

### HTTP file server

- Runs on the current Wi-Fi network or, when selected, a device-hosted hotspot.
- Browser login uses **only a rotating six-digit access code**, displayed on the Cardputer; no username is required. A fresh code is issued each server start.
- HTTP port is configurable in Settings; **80** remains the default.
- Hostname is device-specific: `m5knife-<last-six-MAC-hex-digits>.local` (when mDNS works on the network). The screen also displays the IP address.
- The dedicated hotspot Wi-Fi password is **separate** from the six-digit HTTP access code.
- File browse/search, download/upload and file management use the authenticated browser session.

**Security:** This is plain HTTP, not HTTPS. Only use the file server on networks you trust and do not expose it to the public internet.

## Build and upload

Requires Visual Studio Code / PlatformIO and a USB-connected M5Stack Cardputer Adv. The `platformio.ini` file pins the ESP32 Arduino platform and required libraries.

From a PowerShell terminal in the project directory:

```powershell
& "$env:USERPROFILE\.platformio\penv\Scripts\platformio.exe" run -e m5stack-cardputer-adv
& "$env:USERPROFILE\.platformio\penv\Scripts\platformio.exe" run -e m5stack-cardputer-adv -t upload
```

The firmware includes `src/splash.jpg` and `src/icons.bin` as embedded flash assets. Neither needs to be placed on the SD card.

## Important safety notes

- **Back up SD data before testing the FAT32 formatter**. It permanently erases the card and has explicit on-device confirmations.
- While the PC uses USB Mass Storage, **do not access the card from both sides**; safely eject the drive before leaving USB mode.
- Connection logging writes to the SD card and restricts conflicting storage operations.
- Wi-Fi, Bluetooth and network scanning should only be used on devices and networks you are authorised to test.

## Project history

The original v0.7.0 manual remains archived as [docs/README-v0.7.0.md](docs/README-v0.7.0.md). Its older instructions do **not** describe current behaviour. Read the [v0.8.23 manual](docs/MANUAL-v0.8.23.md) for current controls, configuration and troubleshooting; consult [CHANGELOG.md](CHANGELOG.md) for the development history.
