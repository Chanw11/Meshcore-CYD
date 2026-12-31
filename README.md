# MeshCore CYD

**A local MeshCore touchscreen terminal for the ESP32-2432S028 and MeshCore BLE companion radios.**

![ESPHome 2026.12.3](https://img.shields.io/badge/ESPHome-2026.12.3-156a52)
![Release alpha](https://img.shields.io/badge/release-alpha-855a24)

The CYD connects to a MeshCore Bluetooth companion radio over BLE and presents one TCP session to the MeshCore Home Assistant integration. Home Assistant owns the radio message queue. A separate encrypted ESPHome API connection mirrors messages and forwards touchscreen requests.

| Terminal | Hardware | Home Assistant |
| --- | --- | --- |
| Chats, contacts, quick replies and signal monitoring | LVGL, resistive touch, RGB alerts and a microSD archive | Single-client BLE bridge, encrypted API and OTA, optional dashboard |

## Quick start

Already created a generic ESP32 device in Device Builder? **Keep its YAML** and paste [device-builder-add-on.yaml](device-builder-add-on.yaml) at the bottom, after captive_portal. Your generated API key and hotspot password stay in place. Add only the three MeshCore-specific keys from the example secrets file.

For a fresh setup with credentials in the Secrets editor, use the full replacement below.

1. Identify your CYD display preset and back up the current firmware and SD card. The default is ST7789V. Set panel to ESP32-2432S028 for a confirmed ILI9341 board. [Hardware guide](docs/hardware.md)
2. In ESPHome Device Builder 2026.12.3, open your meshcore-cyd device and replace its entire YAML with the GitHub-backed config. ESPHome fetches the firmware package and all three external components from the pinned tag. [Device Builder YAML](device-builder.yaml)
3. Before replacing the YAML, save your existing API key as api_key and fallback hotspot password as meshcore_cyd_fallback_password in Device Builder's Secrets editor. Add the companion radio and HA values from the example. Keep your existing Wi-Fi secrets. Keep secrets.yaml private. Restrict TCP port 5000 to the HA host. [Example secrets](secrets.example.yaml)
4. Validate and compile, then flash the CYD by USB. Install the optional HA adapter separately for live chats and touchscreen sends. [Installation](docs/installation.md) · [HA setup](docs/home_assistant.md)

## Use it in a browser

Add MeshCore Chat to Home Assistant for a ready-made sidebar with contacts, channels and message history. It uses the same MeshCore integration as the CYD. [Web UI setup](docs/web-ui.md)

## Project status

This is an alpha for hardware evaluation. Both display profiles have compiled. Physical testing of touch, BLE pairing, SD durability and OTA remains pending. The touchscreen can browse cached conversations offline. Live messaging requires Home Assistant. [Validation and known limitations](PROJECT_STATUS.md)

| Resource | What it covers |
| --- | --- |
| [Architecture](docs/architecture.md) | Message ownership and firmware layout |
| [BLE bridge](docs/bridge.md) | Pairing, trusted LAN and phone takeover |
| [Storage](docs/storage.md) | Filesystem, privacy, export and recovery |
| [Testing](docs/testing.md) | Host checks and hardware acceptance |
| [Troubleshooting](docs/troubleshooting.md) | Display, network and SD symptoms |
| [Updates](docs/updates.md) | Home Assistant firmware notifications and Device Builder installs |
| [Changelog](CHANGELOG.md) | Changes by version |

For local development, use meshcore-cyd.yaml with the included sources. The vendored BLE bridge retains its [upstream MIT license](components/meshcore_ble_bridge/LICENSE).
