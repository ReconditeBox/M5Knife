# M5Knife changelog

## v0.8.23-dev — approved working baseline (2026-12-01)

- Wi-Fi Scan: pressing Enter on a known protected network reuses its saved password; **E** allows entering a replacement password.
- Retains v0.8.22 Wi-Fi recovery improvements: time-bounded attempts, trying other saved SSIDs, and manual scans that can interrupt unsuccessful reconnects.
- Retains the v0.8.21 PIN-only HTTP login, configurable port, unique mDNS hostname, Connection Logger, browser History Viewer, USB Mass Storage safeguards and launcher UI.

## Main improvements since the repository's previous v0.7.0 snapshot

- **Bluetooth:** BLE HID keyboard with reconnection fixes; advanced read-only BLE/GATT explorer.
- **Wi-Fi:** analyser, scan/reconnect recovery, saved-password reuse.
- **HTTP server:** filename search, configurable port, unique per-device mDNS host, rotating six-digit PIN-only login and session logout.
- **Connection monitoring:** timestamped CSV logger, 3-second reachability checks, Wi-Fi disconnect/reconnect event detection with millisecond timestamps, daily web timelines and three-hour zoom.
- **Storage:** FAT32 SD formatting with explicit confirmations; safer USB host-connection display/exit handling; HTTP file-list pagination and path validation.
- **User interface:** launcher and screen polish, larger HTTP PIN, 5% low-battery warning, clearer build/version status.

The source files in this commit are from the v0.8.23 offline update package. The firmware was approved after on-device testing; a clean PlatformIO build from this GitHub checkout and extended hardware regression tests are not represented here as completed.
