# Architecture and implementation plan

The CYD boots from one of four internal profiles and selects its archive before the SD worker starts. A fresh AES-GCM key and nonce protect each save. With SD mounted, the worker writes and verifies the inactive file of each slot pair in meshcore/radio0.bin through radio7.bin before the controller commits the key and encrypted packet to preferences. A reset discards the active key. SD copies are write-only mirrors. The bridge installs a single IPv4 host filter before polling TCP. A missing host prevents listening.

## Evidence and boundaries

Review baseline (short Git revisions, open issues include PRs)

- [Bridge db6bfde](https://github.com/matthew73210/meshcore-ble-bridge/tree/db6bfde) seeks maintenance. Vendor locally, review MTU handling (#5), require authenticated BLE before accepting TCP. Allow one fixed HA source IP. TCP itself has no authentication. Restrict the LAN.
- [Companion 0ec9083](https://github.com/meshcore-dev/MeshCore/blob/0ec9083/docs/companion_protocol.md) CMD_SYNC_NEXT_MESSAGE consumes queue entries. [Python fb2279f](https://github.com/meshcore-dev/meshcore_py/blob/fb2279f/src/meshcore/tcp_cx.py) implements a length-framed byte stream. Retries (#4255) and queue synchronization (#4208) make automatic replay risky.
- HA owns inbox reads while TCP is connected. The CYD shares the BLE command stream using the [text queue](standalone.md) and pauses socket reads while waiting for a local send or channel reply. Slot scans let HA requests run between reads. See [channel operations](bridge.md).
- ESPHome 2026.12.3, ESP-IDF, [LVGL](https://esphome.io/components/lvgl/) 9.6.0. No installed native SDSPI platform. Use IDF FAT on SPI3 with a separate worker. SPI2 for [MIPI display](https://esphome.io/components/display/mipi_spi/), software SPI for touch. Start near 19 KiB partial buffer, measure internal heap and OTA headroom. [Board evidence](https://github.com/ShanukJ/cyd-starlink/blob/main/docs/hardware/esp32-2432s028-st7789.md) leaves panel selection provisional.
- [MeshCore navigation](https://meshcore.co.uk/blog/meshos-2.html) mixes direct and channel activity. Use four persistent tabs with a small reusable content area and full-screen composition.

## Build sequence and gates

1. Pin tools and review protocols. Keep credentials local. Check package schemas.
2. Bring up display, touch, backlight, PWM, LDR, network and OTA. Add asynchronous SD mount, bounded history and failure fallback.
3. Integrate encrypted BLE, single TCP client, backoff and timed phone release. Reject concurrent sessions.
4. Compile combined configuration. Record image size. Physical gate before deployment requires concurrent peripheral stress and measured heap. Later work remains experimental until this passes.
5. Bind reusable LVGL widgets to controller state. Keep all UI changes on the main loop. Wake with an input guard.
6. Mirror decoded messages over encrypted native API. Use public keys or channel slots for storage, persist unread per conversation, deduplicate before alerts. Centralize LED arbitration.
7. Hold queued texts behind any partial HA frame, GATT write or outstanding HA replies, including contact lists. Route local acceptance and matching direct ACKs to the controller. Forward other pushes. Never replay an ambiguous send.
8. Page contacts, channels and routes from SD. Delegate telemetry and network tools to HA.
9. Inspect available radio capabilities. Gate configuration writes on backup, validation, confirmation and verified readback. Leave unsupported mutations disabled.
10. Add packet and antenna history, HA dashboard and opt-in notifications. Avoid logging secrets.
11. [Standalone ownership](standalone.md) starts after a grace interval or explicit TCP pause. Local replies and radio push events are handled separately. Bound replay to eight frames and validate transitions with simulated frames before testing real devices.
12. Validate host tests, both panel configurations and firmware link. Package tracked source only. Require physical acceptance and soak before tagging a stable build.
