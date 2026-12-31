# Troubleshooting

- Blank or reversed display — check panel preset, backlight, LVGL allocation warnings and [touch calibration](hardware.md).
- BLE down — release phone BLE, check PIN, MAC, takeover time and MTU. Allow a full retry interval. Avoid resetting the companion radio.
- TCP down — verify BLE ready, one client, correct HA source IP and firewall. Reload the MeshCore entry after reconnect.
- Empty inbox — tap the clock to verify BLE, disconnect the phone, choose All under Chats, and open Channels to check the radio list. Test with a new message on the same channel key. Try [Local mode](standalone.md) if the TCP client is idle. Older traffic already consumed by another client may never appear.
- S! or archive busy — check free space, SD errors and worker stack. Safely unmount, then follow [backup and recovery](storage.md). Never format to troubleshoot.
- Resets — record reset reason, minimum free heap, largest block and SD stack. Compare logs with and without the card.
- OTA failure — verify layout, key and heap. Restore matching firmware and HA adapter from a known-good backup. Use ESPHome safe mode or a reviewed USB recovery on the CYD if necessary.
