# Installation

1. Back up the CYD, HA configuration and FAT32 card. Verify the [board and partition layout](hardware.md). Your radio must already run MeshCore Bluetooth Companion firmware. Other nodes can remain in repeater mode.
2. In ESPHome Device Builder 2026.12.3 place meshcore-cyd.yaml, partitions.csv, packages, ui and components together under the configuration directory. Merge the keys in secrets.example.yaml into your private secrets.yaml. Replace every placeholder. Use the actual BLE MAC, numeric PIN and HA VM source IPv4. Restrict plaintext TCP 5000 to HA on a trusted LAN.
3. Set panel, rotation and timezone in the device YAML. For local source defaults, edit firmware.yaml. Configure startup tab, colors, pulse counts and quick replies in packages/controller.yaml. Quiet hours use local time and suppress wake, including before time sync. Equal start and end mean all day.
4. For CLI builds activate a Python 3.12 virtual environment. The second command generates a private key for both native API and encrypted OTA. Save it locally as api_key before validation.

~~~sh
python -m pip install -r requirements.txt
python -c "import secrets, base64; print(base64.b64encode(secrets.token_bytes(32)).decode())"
esphome config meshcore-cyd.yaml
esphome compile meshcore-cyd.yaml
~~~

5. After verifying backups and board, use Device Builder USB installation on the CYD only. Subsequent encrypted OTA updates require the same key and layout. Never distribute built images containing credentials.
6. Release the phone connection and follow [pairing](bridge.md), [HA setup](home_assistant.md) and [SD self-test](storage.md). Install the matching HA adapter and firmware together. Verify [acceptance](testing.md) before daily use.

## Paste into Device Builder

**Existing generic ESP32 device.** Leave your entire YAML in place. Add a blank line after captive_portal and paste the [add-on YAML](../device-builder-add-on.yaml) at the bottom. Add only ha_ipv4, companion_mac and companion_pin to the Secrets editor if your Wi-Fi secrets are already set. Keep the generated keys in your device editor. ESPHome may report that it merged two OTA settings into one encrypted OTA endpoint.

| New secret | Value |
| --- | --- |
| companion_mac | Bluetooth address of the radio running MeshCore Bluetooth Companion firmware |
| companion_pin | Numeric pairing PIN for that same radio |
| ha_ipv4 | LAN IPv4 address of the Home Assistant host |

If you installed an earlier alpha, rename t096_mac and t096_pin to companion_mac and companion_pin. Check the CYD BLE and TCP entity IDs in Home Assistant before updating its examples. HA may retain existing entity IDs.

**Fresh configuration.** Use the full replacement below.

Open meshcore-cyd in ESPHome Device Builder and replace the entire YAML editor contents with the [GitHub-backed YAML](../device-builder.yaml). It includes the fallback hotspot and captive portal. The package and external components use the same release tag. The controller includes the CYD partition table at build time and preserves the existing 4 MiB OTA layout.

Before replacing the YAML, copy your existing api.encryption.key into the Secrets editor under api_key, and your existing wifi.ap.password under meshcore_cyd_fallback_password. Keep wifi_ssid and wifi_password. Add ha_ipv4, companion_mac and companion_pin from your own setup. See [secrets.example.yaml](../secrets.example.yaml) for the expected format. Set the panel and timezone, then validate and compile. For a local source checkout or an offline build, use the modular meshcore-cyd.yaml, or run python tools/device_builder.py to assemble the offline pasteable bundle.

## USB hardware check

The two **CYD-*-USB.factory.bin** files are merged test images for a classic ESP32 with 4 MiB flash. They start with Wi-Fi and BLE disabled, contain no personal credentials, and need USB again for the connected firmware. Use the ST7789 version first for the dual USB board if the controller is unknown. Keep the card out for the first test. Back up existing firmware and settings first. A USB installation can overwrite existing data.

Use a USB data cable and a compatible ESPHome Web browser. Connect to the CYD serial port, choose Install and select one factory image. A manual loader must write the merged file at offset 0x0. Never use an OTA file at this offset. This USB image is for the CYD. If the panel is blank or distorted after a successful boot, check the other controller profile via USB. Stop if neither works and identify the actual panel.

Expect a hardware check with live touch coordinates, raw ADC readings, free heap, SD status and three colored buttons. Press each for a short LED test. Keyboard opens a local quick-reply editor. Open chats explores the offline UI. Return via Setup â†’ Hardware check. The first touch after sleep only wakes the screen. With a backed-up FAT32 card, the SD write test uses a scratch file as described in [storage](storage.md). An empty inbox and disconnected status are expected on this build.


## Read the status bar

The bar alternates between connection names and the CYD IP address. Tap it for details. HA wait means the CYD has yet to receive a recent sync update from the HA adapter. SD off means the card is absent, unmounted or unreadable.

Older builds display B for Bluetooth, W for Wi-Fi, H for Home Assistant sync and S for storage. A plus means ready. A minus or exclamation mark means unavailable.
