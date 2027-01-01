# MeshCore CYD

**A local MeshCore touchscreen terminal for the ESP32-2432S028 and MeshCore BLE companion radios.**

![ESPHome 2026.12.3](https://img.shields.io/badge/ESPHome-2026.12.3-156a52)
![Release alpha](https://img.shields.io/badge/release-alpha-855a24)

The CYD receives and sends chats through a MeshCore BLE companion. With the Home Assistant TCP bridge connected it mirrors live traffic. Without a TCP client it reads the companion directly. Your existing ESPHome YAML works in both modes.

**Upgrading an existing device?** Set `meshcore_cyd_release` to `v0.1.0-alpha.22` and choose **Install → Wirelessly** in Device Builder. If you previously used only YAML secrets for pairing, have those three values handy to enter once after OTA. No Home Assistant files are required. [Standalone use and limitations](docs/standalone.md)

| Terminal | Hardware | Home Assistant |
| --- | --- | --- |
| Chats, contacts, quick replies and signal monitoring | LVGL, resistive touch, RGB alerts and a microSD archive | Single-client BLE bridge, encrypted API and OTA, optional dashboard |

## On the touchscreen

- **Chats** shows recent activity and unread markers. Open a thread and tap **Write** or **Quick reply**. **Chat options** contains history search, mute and export.
- **Channels** shows saved names, latest messages and unread activity. Tap **Search** to filter names or **Refresh channels** to read the radio over BLE.
- **Contacts** opens the directory for direct messages.
- **Back** stays at bottom left. **Home** at bottom right returns to Chats.

Pull down a short distance from the three dots and release for quick controls and tap the gear for **Settings**. Tap the clock or icons for connection details. White Bluetooth and Wi-Fi icons mean enabled. A blue house means the ESPHome API is connected, and a green antenna means the companion is ready. A gray slash means off or disconnected.

On first use tap **Find companion** and verify the MAC, or enter it manually. Set **BLE PIN** and the **Home Assistant IP** on the CYD. Tap **Set** for each, then **Save and restart**. Leave the IP empty to keep TCP disabled. Pull down and tap **Companion** to edit later. [Pairing and recovery](docs/bridge.md#companion-settings)

Swipe right for **Back**. Starting at the left edge briefly shows a back arrow. The rounded square opens Chats. Its badge counts all unread messages. Channels counts just unread channel messages. Choose **Settings / Display & touch / Text size** for small, normal or large list and chat text.

**Test discovery without forgetting your radio.** Disconnect your phone, pull down and tap **Companion / Find companion**. Confirm the 12-second scan, check that the MAC matches and tap Back. This briefly disconnects an idle companion and its TCP bridge. **Saved devices** lets you switch between up to four profiles and their separate SD histories.

Swipe left on a row for **Settings**. In Chats, **Clear** deletes the local conversation history. In Channels, **Leave** removes a joined hashtag from the radio for all clients and keeps the SD archive. Both ask for confirmation. The moving line in the header shows when the CYD is working.

OTA retains valid calibration. Find the guide in **Settings / System & help**.

To join **#1**, tap **Channels → + Join**, type **1** after the prefilled **#**, then tap **Next → Join channel**. The CYD checks for a free slot and verifies the result. Anyone who knows the hashtag can read it. HA stays connected.

Incoming messages wake the screen by default and show a 12-second preview. Saved preferences persist. Check **Settings / Notifications → Wake channel** after an upgrade.

Pull down to switch **Dark mode**. If black looks white, use **Settings / Display & touch / Invert colors**.

Portrait and Eastern time are the defaults. Existing overrides under substitutions take precedence. Set timezone to America/New_York for EST/EDT and rotation to "0" for portrait or "90" for landscape. The status bar opens connection details, including the IP address.

## Quick start

Already created a generic ESP32 device in Device Builder? **Keep its YAML** and paste [device-builder-add-on.yaml](device-builder-add-on.yaml) at the bottom, after captive_portal. Your generated API key and hotspot password stay in place. No extra secrets are needed.

For a fresh setup with credentials in the Secrets editor, use the full replacement below.

1. Identify your CYD display preset and back up the current firmware and SD card. The default is ST7789V. Set panel to ESP32-2432S028 for a confirmed ILI9341 board. [Hardware guide](docs/hardware.md)
2. In ESPHome Device Builder 2026.12.3, open your meshcore-cyd device and replace its entire YAML with the GitHub-backed config. ESPHome fetches the firmware package and all three external components from the pinned tag. [Device Builder YAML](device-builder.yaml)
3. Before replacing the YAML, save your existing API key as api_key and fallback hotspot password as meshcore_cyd_fallback_password in Device Builder's Secrets editor. Keep your existing Wi-Fi secrets. Keep secrets.yaml private. Restrict TCP port 5000 to the HA host. [Example secrets](secrets.example.yaml)
4. Validate and compile, then flash the CYD by USB. [Installation](docs/installation.md) · [Optional HA adapter](docs/home_assistant.md)

## Use it in a browser

Add MeshCore Chat to Home Assistant for a ready-made sidebar with contacts, channels and message history. It uses the same MeshCore integration as the CYD. [Web UI setup](docs/web-ui.md)

## Project status

Alpha hardware evaluation is ongoing. The radio, SD card, touchscreen and OTA still need combined hardware testing. [Known limitations](PROJECT_STATUS.md)

| Resource | What it covers |
| --- | --- |
| [Architecture](docs/architecture.md) | Message ownership and firmware layout |
| [BLE bridge](docs/bridge.md) | Pairing, trusted LAN and phone takeover |
| [Storage](docs/storage.md) | Filesystem, privacy, export and recovery |
| [Testing](docs/testing.md) | Host checks and hardware acceptance |
| [Troubleshooting](docs/troubleshooting.md) | Display, network and SD symptoms |
| [Updates](docs/updates.md) | One-click Home Assistant firmware installs through Device Builder |
| [Changelog](CHANGELOG.md) | Changes by version |

For local development, use meshcore-cyd.yaml with the included sources. The vendored BLE bridge retains its [upstream MIT license](components/meshcore_ble_bridge/LICENSE).
