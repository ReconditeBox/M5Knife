# M5Knife v0.8.23 — User Manual

**Target:** M5Stack Cardputer Adv  
**Firmware:** v0.8.23-dev, approved working baseline (1 December 2026)  
**Repository:** https://github.com/ReconditeBox/M5Knife  
**Scope:** This guide describes the firmware committed at v0.8.23. The older v0.7.0 guide is preserved separately for historical reference.

M5Knife is a keyboard-operated, nine-icon toolkit with SD file operations, USB mass storage, Wi-Fi/network diagnostics, Bluetooth tools, infrared transmission, settings and a connection logger. Most tools work directly on the Cardputer; the HTTP file manager and connection-history viewer are used in a browser.

> **Safety:** Make a backup of your SD card before any formatting or destructive file operation. Use network and Bluetooth inspection only on devices or networks you have permission to test. The HTTP server uses plain **HTTP, not HTTPS**.

## Contents

1. [Hardware and first start](#1-hardware-and-first-start)
2. [Build, upload and GitHub Actions](#2-build-upload-and-github-actions)
3. [Keyboard and navigation](#3-keyboard-and-navigation)
4. [Launcher and tool map](#4-launcher-and-tool-map)
5. [Files and text editor](#5-files-and-text-editor)
6. [SD card details and FAT32 formatting](#6-sd-card-details-and-fat32-formatting)
7. [USB SD-card storage](#7-usb-sd-card-storage)
8. [Wi-Fi connections and analyser](#8-wi-fi-connections-and-analyser)
9. [Network utilities](#9-network-utilities)
10. [HTTP file server and hotspot](#10-http-file-server-and-hotspot)
11. [Connection Logger](#11-connection-logger)
12. [Connection History viewer](#12-connection-history-viewer)
13. [Bluetooth Explorer and HID keyboard](#13-bluetooth-explorer-and-hid-keyboard)
14. [Infrared transmitter and remote library](#14-infrared-transmitter-and-remote-library)
15. [Settings and configuration](#15-settings-and-configuration)
16. [Status, About and low battery](#16-status-about-and-low-battery)
17. [Troubleshooting](#17-troubleshooting)
18. [Limits, security and known issues](#18-limits-security-and-known-issues)
19. [Repository layout](#19-repository-layout)

## 1. Hardware and first start

- Requires an **M5Stack Cardputer Adv**, a USB connection for flashing/power and, for storage-related tools, a microSD card.
- M5Knife is **not** the separate Cardputer CP/M project. Do not flash it to unrelated M5Stack devices without adapting and testing the hardware definitions.
- The splash image and the nine launcher images are **embedded in firmware flash**. The SD card is not required for the launcher itself.
- At startup M5Knife attempts to mount the SD card, loads saved configuration from ESP32 non-volatile storage (NVS), initialises USB mass-storage support with no exposed media, and may begin joining a saved Wi-Fi network.
- A FAT32 microSD card is appropriate for file manager and logger use. Insert one before starting file or logging tasks; back up existing content before trying the formatter.
- The display has 240 × 135 pixels. Long labels may be shortened on the Cardputer; the browser interface gives more room for filenames.

## 2. Build, upload and GitHub Actions

Install **Visual Studio Code**, **PlatformIO** and the USB drivers required by your computer/Cardputer. Clone or download this repository. The checked-in PlatformIO environment is named **m5stack-cardputer-adv** and pins the ESP32 Arduino platform and library versions.

In the project directory, from a Windows PowerShell terminal:

~~~powershell
& "$env:USERPROFILE\.platformio\penv\Scripts\platformio.exe" run -e m5stack-cardputer-adv
& "$env:USERPROFILE\.platformio\penv\Scripts\platformio.exe" run -e m5stack-cardputer-adv -t upload
~~~

The first build must obtain its libraries and toolchain. A successful compilation is **not** the same as a successful upload or device test.

**GitHub Actions:** The repository contains [an automated PlatformIO workflow](../.github/workflows/build.yml), triggered by pushes to the **main** branch and optionally by **Run workflow** in GitHub Actions. It checks out the code, installs PlatformIO, compiles the firmware and publishes a downloadable **M5Knife-Cardputer-Adv-firmware** artifact containing **firmware.bin** and **firmware.elf**. Artifacts may expire under GitHub's retention policy. A clean GitHub build of the approved source completed successfully on 1 December 2026; hardware behaviour must still be tested on the Cardputer.

Do not assume that flashing firmware.bin at address zero supplies a complete bootloader/partition image. For normal installations, use PlatformIO's upload target.

## 3. Keyboard and navigation

| Key | Normal use |
| --- | --- |
| **Left / Right** | Select one of the nine launcher icons; move or adjust settings where supported |
| **Up / Down** | Navigate menu rows, file lists, scan results and text |
| **Enter** | Open selected item, execute a menu command, or confirm input |
| **B** | Back to the previous menu (where supported) |
| **G0** (hardware button) | Return to the main launcher, with safeguards described below |
| **R** | Refresh or rescan on screens that offer it |
| **Del** | Delete a character in input screens; sometimes acts as Back in menus |
| **Fn + grave-accent key** | Escape/cancel many input screens |
| **Fn + S** | Toggle key click/beep globally, except when editing text, where it saves the file |

The Cardputer's printed arrow positions are the keys **; , . /**. These work without Fn for navigation in most menus; **W/A/S/D** also work as navigation alternatives. **Important:** Some tools use letters such as A, D or S as shortcuts; follow the instructions at the bottom of the current screen. In text edit mode, use **Fn + arrow keys** to move the cursor so that letters and punctuation remain available for typing.

**G0 exceptions and background behaviour:**

- During **USB Storage**, eject safely on the computer before returning; G0 will not unmount media in the middle of active host use or a transfer.
- During unsaved text editing, G0 leads to the **Save / Discard / Back** decision; it does not silently discard edits.
- G0 **stops the HTTP server** when leaving its screen.
- G0 **stops Bluetooth HID keyboard mode**, disconnecting/ending advertising.
- G0 **does not stop an active Connection Logger**. Stop it explicitly using Enter in its own tool.

## 4. Launcher and tool map

There are **three fixed groups of three icons**:

| Icon | Purpose | Entry point |
| --- | --- | --- |
| **FILES** | SD browser, text viewer/editor, card details and FAT32 formatting | Main launcher |
| **USB** | Expose the SD card to a computer as USB Mass Storage | Main launcher |
| **WIFI** | Scan/join wireless networks; open Wi-Fi Analyser | Main launcher |
| **NETWORK** | IP/DNS/ICMP/TCP diagnostics, HTTP server and logger | Main launcher |
| **BLUETOOTH** | BLE Explorer or Bluetooth HID keyboard | Main launcher |
| **INFRARED** | NEC transmitter and configured NEC/Samsung remote profiles | Main launcher |
| **SETTINGS** | Auto Wi-Fi, time, display, configuration import/export, HTTP port | Main launcher |
| **STATUS** | IP/MAC, SD, memory, battery, firmware, build and clock | Main launcher |
| **ABOUT** | Project information and GitHub QR code | Main launcher |

The **red border** indicates the selected launcher icon. Move left/right and press Enter.

## 5. Files and text editor

Select **FILES**. Directories appear before files and are sorted by name; the on-device listing is limited to **512 entries** per folder. Use Up/Down and Enter to open a folder or a text file. **B** goes to the parent folder; B at the SD root returns home.

| Key in Files | Action |
| --- | --- |
| **R** | Retry SD mount / refresh current folder |
| **N** | Make a new folder |
| **T** | Make an empty text file |
| **E** | Rename selected file or folder |
| **X** | Delete selected item; requires Y confirmation |
| **M** | Open the SD-card Disk menu |
| **Enter** | Open folder or text file |
| **B** | Parent folder / back |

Deletion of a directory succeeds only if it is empty. A failed read or oversized file displays a warning.

### Text viewer and editor

The built-in viewer handles **text files up to 8,192 bytes**; it is not a general binary-file editor. Select a file and press Enter. In viewing mode, use Up/Down to scroll, **F** to find text, **E** to start editing, and B / Fn + grave-accent to return.

While editing:

- Type normally; move with **Fn + arrow keys**.
- **Del** deletes the preceding character; Enter inserts a new line.
- Press **Fn + S** to save.
- The edit buffer is limited to **8,192 characters**; longer content cannot be edited.
- Exit with **Fn + grave-accent** or G0. If edits are unsaved, select **S** to save and exit, **D** to discard, or **B** to return to editing.

Text saves use temporary and backup files to reduce the chance of losing an existing file on write failure. Make regular backups for important data.

## 6. SD card details and FAT32 formatting

Open **Files → M (Disk)**. Select **Card details** for capacity and used space, or **Format SD card (FAT32)** to prepare a spare card.

### Formatting procedure — destructive

1. Make sure the card has **no irreplaceable data**. Formatting erases its existing files and partition contents.
2. **Stop USB Storage**, the **HTTP file server** and the **Connection Logger**. Formatting is blocked while these own or use the card.
3. Make sure the battery is above the low-battery warning threshold, preferably with external power connected.
4. Open **Files → M → Format SD card (FAT32)**.
5. Read the warning, then press **Y**.
6. Type **FORMAT** and press Enter. This is a second, deliberate confirmation.
7. Keep power connected and do not remove the card during formatting. M5Knife writes and verifies the FAT32 layout, then attempts to remount the card.

The built-in formatter supports cards with **512-byte sectors** in the approximate **512 MiB to 128 GiB** range. Unsupported cards are rejected. If verification or remounting fails, use a PC to repair/reformat the spare card and do not assume the old data can be recovered. This formatter must be tested on spare media; its presence is not a substitute for backups.

## 7. USB SD-card storage

Open **USB** from the launcher to present the mounted SD card as a **USB Mass Storage** device to the attached PC.

The Cardputer displays:

- **WAITING FOR HOST**: USB has been enabled but no computer has enumerated it.
- **HOST CONNECTED**: the computer has established the USB device connection.
- Read/write counts, errors and transfer timing diagnostics.

Use **R** to refresh the screen. Read and write the card from the computer, but **do not simultaneously manipulate its FAT filesystem from the Cardputer**. When finished, use your computer's **Safely Remove / Eject** action and then press **G0**. If a host is still using the card or a transfer is pending, the firmware refuses unsafe release; wait and retry G0.

If no host ever connected, G0 can leave USB mode without a computer-side eject. USB mode is blocked while the Connection Logger runs, to avoid competing access to the SD card.

## 8. Wi-Fi connections and analyser

### Wi-Fi Scan

Select **WIFI**. The firmware scans for nearby **2.4 GHz** networks, listing SSID, RSSI in dBm and a marker for secured networks. A blank-name entry is shown as **<hidden>**, and joining a hidden SSID via this screen is unsupported.

| Key in Wi-Fi Scan | Action |
| --- | --- |
| **Enter** | Join highlighted network; automatically reuse its saved password if one exists |
| **E** | Enter a replacement password for a secured network |
| **P** | Save credentials for the currently connected selected network |
| **L** | Load/use saved credentials for highlighted SSID |
| **D** | Disconnect Wi-Fi |
| **R** | Scan again |
| **A** | Open Wi-Fi Analyser |
| **B / G0** | Return to launcher |

An **unsaved secured** SSID prompts for a password, which is shown as typed on the small screen. A saved password is reused without prompting. An open network joins without a password. A manual connection attempt times out after about **18 seconds**. After connecting successfully with a new or replacement password, press **P** to save it. Up to **16** SSID/password pairs are stored in NVS-backed configuration.

When **Auto WiFi** is enabled, M5Knife attempts saved networks in order, allowing approximately **12 seconds per network**, and retries after the saved list has failed with a **60-second pause**. Opening the manual scanner interrupts unsuccessful automatic attempts so it does not become trapped on an absent network. A working connection is preserved during scanning.

### Wi-Fi Analyser

From Wi-Fi Scan, press **A**. The analyser lists nearby 2.4 GHz access points; press **Enter** for a selected AP's BSSID, channel, security, RSSI and approximate strength. Press **C** for channel overlap estimates across channels 1–13, or **R** to rescan. The analyser offers a rough **best of channels 1/6/11** recommendation based on the detected APs' signal levels and overlap — **not** a measured traffic/utilisation score.

In an AP detail screen, press **S** for a signal-history graph. It samples a directly connected AP about once per second or performs nearby scan-based readings about every five seconds. Exit with B.

## 9. Network utilities

Select **NETWORK** for these choices:

| Menu entry | What it does |
| --- | --- |
| **Network info** | Local IP, gateway, subnet mask, DNS server, Wi-Fi MAC, SSID and RSSI |
| **DNS lookup** | Resolve an entered hostname/IP |
| **Ping** | Send three ICMP echo attempts and report replies/timeouts |
| **TCP port scan** | Test common ports on one specified host with short TCP connects |
| **LAN scanner** | Scan a user-selected or suggested local IPv4 range of **1–256 addresses** |
| **HTTP File Server** | Web file manager over existing Wi-Fi, with PIN login |
| **HTTP Hotspot** | Host a Wi-Fi network for direct access to the web file manager |
| **Connection Logger** | Record Wi-Fi/internet changes to timestamped CSV files |

DNS, ping, TCP scan and LAN scan require an established Wi-Fi connection. Enter a host, IP address or range when prompted. The single-host port scan checks ports **21, 22, 23, 25, 53, 80, 110, 139, 443, 445, 3389, 8080**; the LAN scanner checks a smaller set of common ports per address. These are **TCP availability probes**, not device-vulnerability assessments. While scanning a range, B can cancel with partial results and G0 returns home.

## 10. HTTP file server and hotspot

### Starting and reaching the server

1. Insert a readable SD card.
2. For normal operation, join your home Wi-Fi and select **Network → HTTP File Server**.
3. The Cardputer displays a new **six-digit access code**, the device's URL and an IP-address fallback.
4. Open the displayed address on a phone or PC connected to the same LAN. The typical mDNS form is:

   **http://m5knife-a1b2c3.local**

   The six-character suffix is the last three bytes of that Cardputer's factory Wi-Fi MAC address. It is stable on that device and makes collisions between a few Cardputers unlikely, though a shortened MAC is not mathematically guaranteed unique across all hardware.
5. On the browser login page, enter **only the six-digit code**. **No username** is needed.

With the default port **80**, the URL does not show a port. For a configured port such as 8080, use **http://m5knife-a1b2c3.local:8080** or the displayed IP address with **:8080**. mDNS must work on your router and client; if not, use the IP address. Press **Q** on the Cardputer's server screen for a URL QR code.

The code **changes every time the HTTP server starts** and the old code immediately becomes invalid. The browser receives an authenticated session cookie; an idle session expires after roughly **12 hours**, and there is a **Log out** button. After **six failed login attempts** the server imposes a **60-second lockout**. Restarting the server invalidates all browser sessions.

**HTTP Hotspot** deliberately creates a separate Wi-Fi access point so a phone/PC can connect directly without a router. Press **Q** to cycle its QR screens (Wi-Fi joining / server URL). The hotspot's WPA2 Wi-Fi password is **separate from the rotating HTTP code** and is configurable. For uninterrupted broadband monitoring, use the regular server on the home network, **not** hotspot mode. Hotspot mode is blocked when the logger is active if explicitly selected.

**Important:** In the current source, choosing the normal HTTP File Server while the Cardputer is *not* connected to Wi-Fi can automatically fall back to its own hotspot. Check the screen's **HTTP FILES / HTTP HOTSPOT** heading; if broadband logging is active, avoid switching the radio into hotspot mode.

### Browser file manager

The authenticated browser interface provides:

- SD folder tree, directory navigation, space usage, and **32 entries per page** with Previous/Next.
- Filename search across folders (case-insensitive partial matches). Search runs in bounded steps; an extremely large card can hit scan/result limits and show an incomplete-results warning.
- File download and browser preview for supported content types; unknown types download rather than execute.
- Upload a file into the current folder, create a folder, rename a file/folder, or delete an item.
- **Connection History** link to the logger's read-only charts, plus **Log out**.

Uploads **do not overwrite existing files silently**. Folder deletion requires an empty folder. The browser has **no in-place text editor**; use the Cardputer's built-in small-file editor or download/edit/reupload under a new name. The path validator rejects invalid names/overlong paths and parent-directory traversal.

Press **G0** on the Cardputer to stop the HTTP server. A loss of the underlying Wi-Fi connection also stops the normal server. An active logger continues running independently of that server.

### Security considerations

This is **plain HTTP**. Codes, cookies and transferred file contents can be exposed to observers on the network. **Do not forward its port from your router or expose it to the public internet.** Use only trusted LANs, avoid putting sensitive files on the served SD card, and stop the server when not needed.

## 11. Connection Logger

Open **Network → Connection Logger** and press **Enter** to start; press **Enter** again to stop. The logger continues running in the background when you leave the screen with B or G0. It **does not automatically restart after a reboot**; start it again after power cycling.

The logger needs a writable SD card. USB Storage and SD formatting are restricted while logging is active. HTTP File Server on an already connected Wi-Fi LAN can run concurrently, allowing you to inspect charts while recording.

### How connectivity is measured

- **Wi-Fi:** The ESP32's station connection/IPv4 state is sampled, and the driver also reports **disconnected**, **station stopped** and **IP acquired** events. These events can capture Wi-Fi disconnections that occur between internet probes.
- **Internet:** Every **3 seconds** the background worker tries a bounded TCP connection to **1.1.1.1:443** (Cloudflare); if that fails, it tries **8.8.8.8:853** (Google). Each TCP attempt has an approximately **1.2-second timeout**. If either succeeds, the test marks internet **UP**; if neither succeeds, **DOWN**.
- Failed internet tests are recorded on the first observed failure; the logger does **not** require two consecutive failures.
- An **hourly HEARTBEAT** is written even if the connection stays unchanged.

This is a reachability check, **not** a bandwidth, packet-loss, streaming-video or DNS-resolution test. The two endpoints might be filtered while other internet services work, or streaming might stall even when both TCP probes succeed. A loss shorter than three seconds may escape internet polling, whereas Wi-Fi driver disconnect events can be captured with millisecond timestamps when the driver actually reports them.

### CSV files and timestamps

Each new session gets its **own** file in the **SD card root**, for example:

~~~text
/CONNECT_20261201_203000_UTC.CSV
~~~

If there is no trustworthy UTC time when logging starts, the firmware initially uses **CONNECT_UPTIME_...CSV** and attempts to rename it to a UTC-based filename after the clock synchronises. Name collisions receive numeric suffixes; existing files are preserved.

CSV column names are:

~~~csv
utc_time,uptime_seconds,event,wifi,internet,ssid,rssi_dbm
~~~

- **utc_time**: UTC timestamp with up to millisecond precision when synchronised; otherwise **UNSYNCED**.
- **uptime_seconds**: device time since boot, with decimal milliseconds; this is **not** elapsed time since the logger started.
- **event**: transition/start/stop/heartbeat information.
- **wifi / internet**: **UP**, **DOWN** or **UNKNOWN**.
- **ssid**: CSV-quoted Wi-Fi network name.
- **rssi_dbm**: Wi-Fi signal measurement, when available.

Illustrative event types include **LOGGER_STARTED**, **INITIAL_STATE**, **WIFI_LOST**, **WIFI_RESTORED**, **INTERNET_INITIAL_STATE**, **INTERNET_LOST**, **INTERNET_RESTORED**, **HEARTBEAT**, **SSID_CHANGED**, **CLOCK_SYNCHRONISED**, **WIFI_EVENT_QUEUE_OVERFLOW**, and **LOGGER_STOPPED**. Some states begin as **UNKNOWN** until the first probe completes.

Events are appended and the file is closed after each successful flush rather than held open for weeks. The firmware can buffer **up to 32 pending CSV rows** when the SD card cannot be written. The on-screen **Buffered / Dropped** indicators and error messages matter: missing or dropped events mean the timeline may have gaps. If storage is missing or full for too long, data can be lost. Hourly heartbeat rows show the recorder was operating at those moments, not that every instant was tested successfully.

For multi-week runs, supply reliable external power, use a good SD card and check free space and the logger's error display periodically.

## 12. Connection History viewer

With the logger's CSVs on the SD card, start **Network → HTTP File Server**, sign in with its current six-digit code, then click **Connection History**.

The browser fetches matching **CONNECT_*.CSV** recordings (including legacy **CONNECT.CSV**) and builds the display locally. Available functions include:

- Last seven days, last thirty days or a chosen date range.
- One **24-hour row per day** for **Wi-Fi** and one for **Internet**.
- **Green = UP**, **red = DOWN**, **grey = unavailable/not reliably monitored**.
- **Zoom day** opens **eight three-hour sections**: 00–03, 03–06, 06–09, 09–12, 12–15, 15–18, 18–21 and 21–24.
- Short outage spans are drawn with a minimum visible width **for readability only**; clicking them shows the underlying recorded times and duration.
- Daily summaries and export of a daily summary CSV. Original recordings can also be downloaded.

Charts use **UK local time (Europe/London)**, including daylight-saving transitions, while the source CSV uses **UTC**. When reliable UTC is initially absent, the viewer can reconstruct some earlier timestamps using uptime and a later clock anchor; periods it cannot establish stay grey. Long, unexplained gaps between readings also remain grey rather than being counted as confirmed uptime. Availability percentages **exclude unknown intervals**.

**Interpretation:** If Wi-Fi remains green but internet turns red, the Cardputer stayed associated with its router while the external TCP reachability tests failed. If both go red at the same time, the Cardputer lost its Wi-Fi link. These observations diagnose the **Cardputer's** path, not necessarily the precise reason another device such as a TV stopped streaming.

## 13. Bluetooth Explorer and HID keyboard

Open **BLUETOOTH** for two choices:

### BLE Explorer / Scan

Run a BLE scan, use Up/Down to select a discovered device, press **Enter** for its advertisement details (name, MAC, RSSI, manufacturer data and advertised UUIDs), then Enter again to attempt GATT service discovery. Browse services and characteristic metadata with Enter and B.

The explorer is **read-only**: it does not send characteristic writes or control the selected device, and the characteristic screen displays metadata/properties rather than a general remote-value editor. Scan results are limited and discovery can fail on devices requiring pairing or not exposing services.

A GATT operation that exceeds about **18 seconds** triggers a **timeout warning**. The BLE SDK may still be stuck internally. G0 remains usable, but the firmware does not forcibly kill a task inside the Bluetooth stack. If the screen offers **R restart firmware**, use it to recover after a persistent timeout.

### Bluetooth Keyboard

Select **Bluetooth Keyboard**. Pair the device named **M5Knife Keyboard** from a phone, tablet or PC supporting Bluetooth LE HID keyboards. Once connected, typing on the Cardputer sends keystrokes to the host. **Fn + arrows** send arrow keys, **Fn + 1 through =** send F1–F12, and the Cardputer **Opt** key maps to a GUI (Windows/Command) modifier. G0 remains a local exit button, not a keystroke to the host.

The firmware preserves BLE pairing/bond information and supports reconnection, but host-side settings can affect whether a phone's on-screen keyboard appears while a hardware keyboard is attached.

## 14. Infrared transmitter and remote library

Open **INFRARED**. The menu provides:

- **Manual transmit:** Set a **16-bit NEC address** with **A**, a **byte command** with **C**, and press **Enter** to send a NEC command.
- **Remote control:** Choose one of six configured buttons: POWER, VOLUP, VOLDOWN, CHUP, CHDOWN, MUTE. Enter transmits a configured command.
- **Remote library:** Select a previously imported profile.
- **IR information:** Shows supported protocols and configuration notes.

Profiles are configured via **M5KNIFE.CFG** and imported through Settings. Up to **eight** profiles can be used. Slot 1 is **[REMOTE]** (or [REMOTE1] when the first is absent); subsequent slots are **[REMOTE2]** through **[REMOTE8]**. A section contains **NAME**, **PROTOCOL=NEC** or **PROTOCOL=SAMSUNG**, hexadecimal **ADDRESS**, and optional six button codes.

Example format (replace codes with ones appropriate for your device):

~~~ini
[REMOTE]
NAME=Sample Television
PROTOCOL=NEC
ADDRESS=00FF
POWER=12
VOLUP=13
VOLDOWN=14
MUTE=15

[REMOTE2]
NAME=Another Sample
PROTOCOL=SAMSUNG
ADDRESS=E0E0
POWER=40

[IR_LIBRARY]
SLOT=1
~~~

The example values are **illustrative**, not guaranteed commands for a particular television. Samsung profiles use the firmware's conventional 16-bit address plus command representation. The transmitter uses the Cardputer Adv IR output pin **GPIO44**.

## 15. Settings and configuration

In **SETTINGS**, Up/Down selects a row; Left/Right or Enter adjusts/activates according to the row.

| Setting/menu item | Behaviour |
| --- | --- |
| Auto WiFi | Enable/disable attempts to reconnect to saved SSIDs |
| NTP sync | Enable/disable clock synchronisation when connected |
| Timezone | Whole-hour UTC offset, from -12 through +14, for the Cardputer's clock |
| Brightness | Adjust LCD brightness |
| Sleep | Dim display after idle time; 0 means never |
| Save settings | Persist current general settings to NVS |
| Sync time now | Request NTP synchronisation |
| Import config from SD | Validate and import **/M5KNIFE.CFG** into NVS |
| Export config to SD | Write the current NVS-backed configuration to **/M5KNIFE.CFG** |
| HTTP port | Enter a TCP port **1–65535** (default **80**); this particular change saves immediately |

**Fn + S** toggles keyboard beeps and saves that preference independently of general settings. NTP uses external time servers when Wi-Fi is connected. The timezone setting is a **fixed UTC offset** on the Cardputer; the browser's Connection History viewer separately uses UK daylight-saving-aware time.

### M5KNIFE.CFG structure

M5Knife validates imports, keeps the primary live configuration in ESP32 NVS and allows an SD export/import using **/M5KNIFE.CFG**. The file must include **[SETTINGS]** and **[HTTPD]** and must not exceed **16 KiB**. Names and range limits are checked; an invalid import is rejected rather than replacing the previous valid settings.

An illustrative configuration (do **not** publish real passwords) is:

~~~ini
[SETTINGS]
AUTO_WIFI=1
NTP=1
BRIGHTNESS=128
SLEEP_MIN=0
TZ_HOURS=0
KEY_BEEP=0

[WIFI]
SSID1=ExampleHomeNetwork
PASS1=replace-with-your-own-password
SSID2=ExampleBackupNetwork
PASS2=replace-with-other-password

[HTTPD]
PORT=8080

[HOTSPOT]
SSID=M5Knife-Example
PASSWORD=replace-with-a-strong-WPA2-password

[REMOTE]
NAME=Sample Remote
PROTOCOL=NEC
ADDRESS=00FF
POWER=12
~~~

Key points:

- Wi-Fi records use matching **SSID1/PASS1** through **SSID16/PASS16** pairs. The exact saved-network password is reused by Wi-Fi Scan.
- **[HTTPD] PORT** chooses the browser server's TCP port. **There is no HTTP username**.
- The six-digit HTTP login code is generated per server session, **not a permanent editable password**. Legacy **USERNAME**, long HTTP **PASSWORD** and old **ACCESS_CODE** keys are removed during migration.
- **[HOTSPOT] PASSWORD** is a separate persistent WPA2 key, not the HTTP login code; the built-in default is replaced with a generated credential during initial hardening.
- IR profiles use the REMOTE sections described above; an **[IR_LIBRARY] SLOT** value records the chosen remote.
- The SD-exported configuration can contain **Wi-Fi and hotspot passwords in plaintext**. **Never commit it to a public GitHub repository, post screenshots showing credentials, or share it unredacted.**
- Unrecognised config keys may be retained for compatibility, but unsupported keys do not create new features.

## 16. Status, About and low battery

**STATUS** shows connected SSID, local IP, Wi-Fi and Bluetooth MAC addresses, SD capacity/used/free space, heap statistics, battery percentage/voltage, firmware version, build date/time and clock. Use Up/Down to scroll and **R** to refresh.

**ABOUT** identifies the project, credits, firmware/build information and provides a GitHub QR code (Enter or Q).

When a valid battery reading reaches **5% or lower**, M5Knife displays an approximately **eight-second non-modal LOW BATTERY alert**, waking the screen if necessary, and leaves a warning in the footer. The alert rearms after the measured level reaches **9% or above**. It does **not** power off the Cardputer or terminate storage operations; provide power and finish writes safely.

## 17. Troubleshooting

| Symptom | What to check |
| --- | --- |
| **SD not mounted** | Insert/reseat a known readable SD card; try Files → R. Avoid unplugging a card while writes are occurring. |
| **Formatter blocked / SD busy** | Stop Connection Logger, HTTP file server and USB Storage; check battery; use only supported spare media. |
| **USB waiting for host** | The interface is enabled but the PC has not enumerated it. Check USB data cable/host connection. |
| **G0 won't leave USB Storage** | Safely eject on the PC, wait for writes to finish and press G0 again. Do not force-remove the card mid-transfer. |
| **Wi-Fi Scan finds nothing after auto-connect failure** | Open Wi-Fi Scan and press R. v0.8.23 cancels unsuccessful auto attempts; verify the AP is 2.4 GHz and in range. |
| **A known SSID asks for a password** | Check whether its password was explicitly saved with P after a successful connection. Saved credentials must match the SSID. |
| **Known password no longer works** | Highlight the SSID and press E to enter a replacement; after connecting, press P to save it. |
| **HTTP hostname not found** | Use the IP URL displayed on the Cardputer, including the configured port. Check same network/subnet and local mDNS support. |
| **HTTP code rejected** | Read the current six digits from the Cardputer. They rotate at each server start; old browser sessions are invalidated. Six failures lead to a temporary lockout. |
| **Cannot reach HTTP server during Wi-Fi outage** | The normal HTTP service stops when its Wi-Fi link disappears; logging can continue independently. Reconnect and start HTTP again. |
| **Connection History is empty/grey** | Start logger, verify SD is writable, check CSV files, clock sync and browser date range. Unknown gaps are deliberately grey. |
| **Television freezes but internet chart stays green** | TCP connectivity probes can miss packet loss, latency spikes and streaming-specific faults. The logger monitors the Cardputer, not the TV. |
| **CSV shows UNSYNCED** | Connect Wi-Fi, enable NTP, request time sync. Early timestamps may be reconstructed later from uptime. |
| **Logger shows Buffered/Dropped or SD write failed** | Check SD presence, writeability/free space and power. Missing events may create unknown chart periods. |
| **BLE GATT discovery hangs** | Exit via G0; if the firmware offers R restart after its timeout, use that. |
| **Phone's onscreen keyboard disappears after HID pairing** | Check the phone's physical-keyboard/onscreen-keyboard preference. This is host OS behaviour. |
| **Firmware shown as v0.8.18 in small header** | See [Known cosmetic version label](#18-limits-security-and-known-issues); About/Status show the actual built firmware constant. |

## 18. Limits, security and known issues

- **Known cosmetic issue in the approved v0.8.23 source:** The small fixed header banner still draws **v0.8.18**, even though the firmware's version constant and About/Status screens report **0.8.23-dev**. This manual documents that discrepancy; **no firmware code was modified** as part of documentation work.
- Only the Cardputer Adv is supported by this firmware without porting. The Wi-Fi analyser operates on **2.4 GHz**; it does not measure 5 GHz/6 GHz channel utilisation.
- The connection logger is a useful **event/reachability record**, not a calibrated network performance instrument. It can miss short internet failures and cannot conclusively identify the ISP, router or TV as the root cause.
- An HTTP server listening on the LAN uses **unencrypted HTTP**, even though login is protected by a rotating code and browser session. Restrict use to trusted networks, **never open router port forwarding**, and avoid sensitive files.
- The current HTTP File Server can create a hotspot when normal Wi-Fi is unavailable. This is undesirable for simultaneous home-network monitoring; verify the mode before relying on long-running logs.
- Bluetooth GATT operations can hang inside the underlying BLE library; the firmware uses a timeout warning and explicit restart option rather than forcibly terminating an unsafe task.
- USB and FAT32 formatting involve raw SD-sector access and are potentially destructive. Always eject safely, use spare media for formatter testing and maintain backups.
- Saved Wi-Fi and hotspot secrets exported to SD are plaintext; secure or delete backup copies as appropriate.
- Running for weeks needs external power, reliable media and sufficient free storage. A device reset or power failure cannot generate valid heartbeat/event records while it is off.
- A successful automated firmware build proves code compiles and links, **not** every hardware feature on a specific unit.

## 19. Repository layout

| Path | Contents |
| --- | --- |
| **src/main.cpp** | Firmware entry point, launcher, tools, HTTP server, settings and navigation |
| **src/ble_keyboard.h** | BLE HID keyboard implementation |
| **src/ble_explorer.h** | Read-only BLE advertisement and GATT explorer |
| **src/wifi_analyzer.h** | Wi-Fi scan analysis and RSSI signal graph |
| **src/connection_logger.h** | Wi-Fi events, TCP reachability worker, CSV output |
| **src/connection_history_page.h** | Browser-side Connection History page |
| **src/sd_fat32_formatter.h** | FAT32 layout/formatting implementation |
| **src/splash.jpg**, **src/icons.bin** | Firmware-embedded artwork |
| **platformio.ini** | Pinned Cardputer Adv build configuration |
| **.github/workflows/build.yml** | Clean build CI and firmware artifact upload |
| **README.md** | Project overview and quick start |
| **CHANGELOG.md** | Development history |
| **docs/README-v0.7.0.md** | Preserved obsolete original manual |

---

**Document maintenance:** This manual is based on the approved v0.8.23 GitHub source, not the older v0.7 README or intermediate offline patch instructions. When firmware changes, re-check controls and configuration against source before revising these instructions.
