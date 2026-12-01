# M5Knife changelog

## v0.8.23-dev — approved working baseline (2026-12-01)

- Wi-Fi Scan: pressing Enter on a known protected network reuses its saved password; **E** allows entering a replacement password.
- Retains v0.8.22 Wi-Fi recovery improvements: time-bounded attempts, trying other saved SSIDs, and manual scans that can interrupt unsuccessful reconnects.
- Retains the v0.8.21 PIN-only HTTP login, configurable port, unique mDNS hostname, Connection Logger, browser History Viewer, USB Mass Storage safeguards and launcher UI.

## Documentation and clean-build verification (2026-12-01)

- Added a full **v0.8.23 user manual** at [docs/MANUAL-v0.8.23.md](docs/MANUAL-v0.8.23.md), covering every tool, keyboard shortcuts, config sections, USB/SD safety, HTTP file server, Connection Logger, browser charts and troubleshooting.
- Updated project README with current manual, automated build instructions and the cosmetic firmware-header version caveat.
- Added the **GitHub Actions PlatformIO build workflow**; clean GitHub build of v0.8.23 **passed**, producing firmware.bin and firmware.elf as a downloadable workflow artifact.
- **Known cosmetic discrepancy:** small UI header still displays v0.8.18 while About/Status use the v0.8.23-dev firmware constant. Firmware source intentionally unchanged in this documentation update.

## Main improvements since the repository's previous v0.7.0 snapshot

- **Bluetooth:** BLE HID keyboard with reconnection fixes; advanced read-only BLE/GATT explorer.
- **Wi-Fi:** analyser, scan/reconnect recovery, saved-password reuse.
- **HTTP server:** filename search, configurable port, unique per-device mDNS host, rotating six-digit PIN-only login and session logout.
- **Connection monitoring:** timestamped CSV logger, 3-second reachability checks, Wi-Fi disconnect/reconnect event detection with millisecond timestamps, daily web timelines and three-hour zoom.
- **Storage:** FAT32 SD formatting with explicit confirmations; safer USB host-connection display/exit handling; HTTP file-list pagination and path validation.
- **User interface:** launcher and screen polish, larger HTTP PIN, 5% low-battery warning, clearer build/version status.

The firmware v0.8.23 was approved after on-device testing. A clean GitHub Actions PlatformIO compile/link/artifact build also passed on 1 December 2026. Extended hardware regression testing is not implied by a successful CI build.
