# Validation

Activate a Python 3.12 virtual environment. Use local secrets.yaml populated with example values only for validation. Never install a placeholder build.

~~~sh
python -m pip install -r requirements-dev.txt
python tests/run.py
esphome config meshcore-cyd.yaml
esphome -s panel ESP32-2432S028 compile meshcore-cyd.yaml
esphome compile meshcore-cyd.yaml
~~~

Host simulations cover TCP framing, MTU and rollover, storage recovery, preferences, deduplication, byte budgets, light timing, HA contracts, event filtering, offline replay and antenna sampling. Mocked services cannot validate a running HA installation.

## Standalone and bridge acceptance

- Verify a new message from an unknown sender appears in Public and in a configured test channel while HA reads the companion queue.
- Repeat with the TCP client paused. Send a direct message, verify the ACK, then reattach HA and check that the latest eight locally retrieved messages can replay.
- Reboot and verify SD persistence, search results and graph pagination. Check heap and SD worker stack under concurrent directory refresh and messaging.

## Conversation layout

In portrait and landscape, open a thread with short replies, multiline text, long sender names and a direct ACK. Check that captions wrap outside the bubble, tap a body for details and verify the right-hand scroll controls remain accessible in both themes.

## Menu gesture checks

In More and a long conversation, start a drag on a button, reverse direction, and release over a different row. Repeat at both scroll limits and with uneven pressure. Verify that only the list moves. Pause briefly and tap a row once. Test both arrow buttons, keyboard entry and all calibration targets separately.

## Handoff and panel checks

Test a continuous stream of passive BLE packets while requesting Pause HA & send. Verify pending HA responses finish before the switch. Confirm that timeout returns the draft without sending, and verify reconnect after one accepted submission. Check both color controls across power cycles and test the keyboard on each panel type.

## Portrait UI

Check four calibration targets, both bottom corners and keyboard input in portrait and landscape. Test a known UTC timestamp in winter and summer against New York time. On a configured test channel, verify the one-send confirmation, cancel, radio busy, acceptance and HA reconnect paths. Confirm that the draft survives cancellation and that each successful submission reaches a second radio exactly once.

## Physical acceptance — all pending

Record firmware commit, board marking, radio version, HA versions and timestamps for each run. Use expendable media and authorized test recipients.

- [ ] Check panel colors, corners, touch release, RGB polarity, LDR, timeout and wake without accidental action.
- [ ] Test both boot orders, BLE loss, radio restart, Wi-Fi loss, TCP reset, HA restart and no internet. Confirm one client, blocked unauthorized host and no offline replay of sends.
- [ ] Verify every phone duration, manual release and resume, refresh and unavailable messages consumed by phone.
- [ ] Test present, absent, unreadable, full, removed and replaced card. Verify unrelated files, reserve, warnings, live fallback, self-test and safe unmount.
- [ ] On a disposable copy test interrupted writes, damaged tails, rebuild, long histories, export and restore. Check bridge responsiveness throughout.
- [ ] Send and receive direct and channel messages, bursts, duplicates and failures. Check delivery labels, history pagination, scroll preservation and unread restore.
- [ ] Verify per-thread mute, favorite, mention, quiet hours, LED priorities, persistent unread, individual and all-read, screen off and silent history sync.
- [ ] Verify dashboard and phone alerts, contact tools, signal samples and test results against HA. Confirm original identity, contacts and channels remain intact.
- [ ] Run simultaneous BLE, TCP, Wi-Fi, API, SD and rapid UI use for 24–48 hours. Record free/minimum heap, largest block, SD stack and reconnects hourly. Reject leaks, watchdogs, unexplained drops or duplicate transmissions. Test OTA and rollback separately.

## Build offline test images

Use a private worktree. The test packager writes generated credentials into the ignored .local/device-builder directory. Do not put personal secrets there. Use one build worker on constrained hosts. Save each merged factory image outside the build cache before compiling the next profile.

~~~sh
python tools/device_builder.py --test
esphome -s panel ESP32-2432S028-7789 compile .local/device-builder/hardware-check.yaml
# Copy the reported firmware.factory.bin to CYD-ST7789-USB.factory.bin
esphome -s panel ESP32-2432S028 compile .local/device-builder/hardware-check.yaml
# Copy the reported firmware.factory.bin to CYD-ILI9341-USB.factory.bin
python tools/verify_usb.py CYD-ST7789-USB.factory.bin CYD-ILI9341-USB.factory.bin
~~~

Only distribute the offline USB images. Do not distribute a connected image built with example or personal network settings.
