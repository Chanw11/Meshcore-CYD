# MeshCore Bluetooth companion bridge

## Setup

Choose your radio's **MeshCore Bluetooth Companion** firmware variant. The CYD works with the MeshCore BLE companion protocol and does not check the radio model. A device running repeater mode, USB Companion, or another Bluetooth protocol cannot fill the companion role. The firmware expects a PIN-authenticated Nordic UART Service connection with an ATT MTU of at least 179. Physical interoperability remains to be checked on each radio and firmware combination.


In `secrets.yaml`, set `companion_mac` to the companion radio BLE address, `companion_pin` to its numeric pairing passkey and `ha_ipv4` to the source IPv4 address the CYD sees from the Home Assistant VM. Reserve both addresses in DHCP. Use a BLE scan to find the address of the companion radio you can pair with. An iPhone peripheral UUID cannot substitute for that address.

Disconnect the phone from MeshCore before pairing. After the **Companion BLE** entity turns on, choose TCP in MeshCore-HA, specify the CYD address and use port 5000. The **Companion TCP** entity tracks the accepted socket. ESPHome's encrypted API is separate. Configure the port and initial reconnect delay in [bridge.yaml](../packages/bridge.yaml).

**Network boundary.** Companion TCP is plaintext. The firmware checks one IPv4 host and closes the listener while that client is connected. An address check cannot authenticate a process on that host. Restrict the port with network firewall rules, isolate untrusted peers and never forward this port to the Internet. A trusted client can issue privileged companion commands. Never log packet contents or run another MeshCore client on the HA host during operation.

## Companion settings

Keep the MAC and PIN in Device Builder for the initial configuration and fallback. You can override them on the touchscreen without rebuilding or editing HA.

1. Disconnect the phone from the intended companion. Finish any active send, channel operation or OTA first.
2. Open **More → Radio → Companion**. Tap **BLE MAC**, enter the 12 hexadecimal digits with or without colon or dash separators, then tap **Set**. A MAC change requires entering a PIN too.
3. Tap **BLE PIN**, enter all six digits including any leading zeros, then tap **Set**. Only the new PIN is editable. The existing PIN is never displayed.
4. Tap **Save and restart** and confirm the MAC. Reboot briefly disconnects HA. With Bluetooth enabled and phone handoff off, the bridge connects to the selected address. Check the Companion BLE state. Refresh channels and verify the destination before sending.

A saved pair takes precedence over YAML after reboot and OTA. To revert, choose **Restore YAML settings** and confirm the restart. The override is stored in ESPHome preferences on the CYD, outside the SD archive. PIN masking does not encrypt flash. Treat the device as sensitive. Changing settings does not erase existing Bluetooth bonds. The PIN is used when pairing is requested. History, favorites and contacts are shared on the SD card across radios, including channel history indexed by slot.

## Shared sends

The bridge serializes touchscreen texts with HA commands. It consumes the response to a local send and forwards unrelated push events. TCP backpressure holds new commands during this short transaction. A stalled BLE write or response timeout still triggers normal failure recovery.

### Channel operations

The bridge observes device capacity from normal device info replies. Each scan uses command 31 at complete TCP command boundaries, with an 80 ms gap between slot reads. TCP requests can run in that gap. A concurrent HA channel edit cancels a scan. A local operation claims only its matching response or error and continues forwarding unsolicited traffic. The CYD does not issue inbox reads during a shared scan.

The confirmed hashtag flow follows [meshcore_py set_channel](https://github.com/meshcore-dev/meshcore_py/blob/fb2279f/src/meshcore/commands/device.py) and [the companion protocol](https://github.com/meshcore-dev/MeshCore/blob/0ec9083/examples/companion_radio/MyMesh.cpp). It uses ESP-IDF PSA SHA-256 over the exact hashtag including # and takes the first 16 bytes. An empty name and zero key are both required outside slot zero. The bridge holds the command boundary through the last slot check, command 32 and verification read. It checks both returned name and key. These operations use the radio's standard 50-byte channel frames. A missing reply still triggers the normal BLE timeout recovery.

A confirmed leave reads the selected nonzero slot, checks both name and derived hashtag key, writes a blank record once and verifies the empty response. A mismatched slot stops the operation. The saved visibility mask contains only slot occupancy bits. Archive reads never create subscriptions.

### Repeat detection

For repeat detection the bridge holds up to 32 channel keys in RAM during the authenticated session. It uses the ESP-IDF AES driver to encode only its own outbound channel text according to [MeshCore group framing](https://github.com/meshcore-dev/MeshCore/blob/0ec9083/src/helpers/BaseChatMesh.cpp). It compares the encrypted body with raw flood copies. Keys stay out of logs, HA events and the SD archive. This is a traffic indicator, not sender authentication.

## Lifecycle

- The CYD uses passive scanning, one BLE slot and keyboard-only passkey authentication. It requests MITM-protected encryption. It waits for authentication, Nordic UART characteristics, a usable MTU and the notification descriptor write before serving TCP. When a bonded reconnect produces no pairing event, a successful MITM-protected read of the notification descriptor after five seconds also verifies the link. ESPHome owns MTU exchange and the descriptor write. The setup deadline after a BLE connect event is 30 seconds.
- Supported MeshCore Bluetooth companion builds use [nRF52 BLE UART](https://github.com/meshcore-dev/MeshCore/blob/0ec9083/src/helpers/nrf52/SerialBLEInterface.cpp). Its [frame limit](https://github.com/meshcore-dev/MeshCore/blob/0ec9083/src/helpers/BaseSerialInterface.h) is 176 bytes. MTU must be at least 179 so every permitted command fits one acknowledged GATT write. Each notification maps to one reply. A usable negotiated MTU is accepted even on a non-OK report as discussed in [upstream #5](https://github.com/matthew73210/meshcore-ble-bridge/pull/5).
- [TCP framing](https://github.com/meshcore-dev/meshcore_py/blob/fb2279f/src/meshcore/tcp_cx.py) is `<` for a command or `>` for a reply, two bytes of little-endian length and the payload. Invalid lengths or direction close the socket. The bridge holds one 179-byte input buffer and uses ESPHome's 1024-byte TCP transmit buffer. A stalled peer or missing GATT write completion causes disconnect. Commands never replay. Lost responses after an interrupted send leave delivery unknown.
- BLE failures close the client and retry with 3–60 s backoff. TCP loss starts the [standalone handoff](standalone.md). A returning client waits for a local command boundary. Reload the MeshCore integration if it stops retrying.
- Use **Phone takeover** for 5, 15, 30 or 60 minutes. **BLE disconnect** releases indefinitely. **BLE reconnect** ends takeover or cycles an active link. The remaining time sensor shows seconds, 0 for normal mode and -1 for indefinite release. Only the indefinite choice is stored in ESPHome preferences, subject to the flash write interval. Timed releases expire on reboot. The phone may hold BLE beyond expiration. Disconnect it before expecting the CYD to regain access.
- Takeover immediately closes TCP and cancels unsubmitted data. A write already accepted by the BLE stack may have reached the radio. Check its result before resending. Messages consumed on the phone might never appear in HA or CYD history.

## Maintenance

This local MIT fork is based on [matthew73210/meshcore-ble-bridge db6bfde](https://github.com/matthew73210/meshcore-ble-bridge/tree/db6bfdef4681294bf6439d0d001e8dfeb430b556). Retain [the upstream notice](../components/meshcore_ble_bridge/LICENSE). The fork uses ESPHome 2026.12.3 socket helpers and BLE discovery APIs, removes unbounded vectors and keeps one authenticated command path. Review upstream MTU, GATT cache and TCP changes before updating. Confirm the companion radio firmware still uses these NUS characteristics and frame bounds.

Build [the host test](../tests/bridge.cpp) with `c++ -std=c++17 -Wall -Wextra -Werror tests/bridge.cpp -o bridge-test` and run the resulting executable. It covers fragmented stream reads, invalid headers, payload limits, MTU bounds and takeover timer rollover. It does not exercise actual TCP sockets, pairing, or the HA integration.

On hardware, check first-time and bonded connections, wrong PIN with no TCP listener, blocked source IP, simultaneous clients, radio restarts, Wi-Fi and HA recovery, each release duration, and OTA during idle BLE. Confirm the installed nRF52 UART advertises write-with-response support. Verify contact/channel refresh, incoming and maximum-length outgoing messages. Log heap after repeated reconnects and concurrent SD activity.
