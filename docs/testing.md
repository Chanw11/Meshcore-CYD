# Validation

## Alpha.22 touch and startup checks

Test short and long pulls from the clock with a finger and stylus. Confirm a short pull opens fully, reversing cancels, a tap opens network details, and a right swipe from the left edge shows a brief arrow. Test a quick tap after scrolling, dragging across rows and a noisy lift. Compare BLE-ready to first inbox message with and without a configured HA IP. Check that HA retains its reconnect window and that slow SD writes apply backpressure.

## Alpha.21 on-device checks

1. Upgrade a paired alpha.20 CYD. Confirm its channels, contacts, history and allowed HA IP remain. With the phone disconnected, scan, match the known MAC and tap Back without saving. Verify both BLE and TCP reconnect. Test cancellation, no results, a busy radio and a wrong PIN.
2. Pair a second test radio. Use a distinct test message on the same channel slot of both radios. Check isolation in search, export, unread counts and ordinary chat. Switch back, forget a test profile and re-add it. Confirm the correct archive returns.
3. Test the status bar from Chats and a scrolled settings page. Back and a horizontal right swipe should restore the caller. Check that vertical scrolling never selects a radio or triggers Back. Drag quick controls part way, reverse, release and repeat quickly. Check both power buttons show busy states and recover from a timeout. Restore Wi-Fi before OTA.
4. Check footer badges, the rounded-square icon, all text sizes and battery readings with live and missing telemetry. Measure frame latency and minimum free heap during repeated pulls and SD loads on both panel variants.

Test first boot with only Wi-Fi secrets, calibration, a leading-zero PIN and blank IP. Verify TCP stays closed. Add the HA IPv4 and verify only that host connects. Check SD save, card removal, read-only failure, profile reset and OTA. Test taps on each icon, pull-down, fixed navigation, dark mode and both keyboard layouts on glass.

Check quick controls in both orientations. Tap the clock, pull down from it, and scroll from below the bar. Switch Wi-Fi off and back on without losing BLE. Toggle Bluetooth with Wi-Fi on, then verify the companion and HA TCP recover. Test phone handoff, including restart while released. Verify power recovery with both radios off. Confirm settings and history remain intact. On authorized test radios, verify PIN masking, wrong-input rejection, selection after restart, fallback to YAML and a new pairing challenge. Avoid recording real credentials.

On hardware, check the animated task label during a long search, SD export, BLE scan and delayed radio command. Check busy and failure notices. Swipe rows after scrolling, then cancel both confirmation dialogs. On a designated test companion, leave a disposable hashtag, verify the empty slot independently, restart and check Contacts and Channels. Confirm the SD archive remains accessible. Verify a stale slot or changed key prevents a write.

With HA connected, check that Refresh channels leaves the same TCP client online. On a test radio with a spare slot, confirm a hashtag join, verify the name after power cycling, exchange text with an independently configured radio and check HA still receives unrelated traffic. Rejoin and verify no duplicate slot. Test rejection on a full radio. Do not change a personal radio for automated tests.

Let the screen sleep and send separate channel and direct messages. Check sender, preview, dismissal, Open, timeout, preserved draft, mute, quiet hours, screen lock and a restored Wake channel preference. Check bottom tab labels and touch targets in both orientations.

Send a unique channel text once with a second receiver listening. Verify one outgoing bubble before and after a repeat, reopening the thread and paging across four messages. Confirm a delayed receipt leaves an older page in place. Send the same text in a different second and verify both real sends remain visible. Repeat with an acknowledged direct message and a timeout.

On hardware, leave HA connected through a self-telemetry poll. Send a short channel message and a direct text. Stay in the thread and verify the queued bubble updates without re-entry. Compare the remote copy with the SD record. Check a smile, heart, thumbs-up with skin tone, smart quotes and an unsupported emoji in the thread and chat preview.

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

In Settings and a long conversation, start a drag on a button, reverse direction, and release over a different row. Repeat at both scroll limits and with uneven pressure. Verify that only the list moves. Pause briefly and tap a row once. Test both arrow buttons, keyboard entry and all calibration targets separately.

## Handoff and panel checks

Maintain an active TCP connection during a contact sync and a channel send. Check that HA receives its own replies and passive events. Verify the receiver sees a single transmission. Test a matching repeater copy, zero-hop copy, unrelated payload and a direct ACK. Repeat in both display themes.

## Portrait UI

Check calibration targets, both bottom corners and keyboard input in portrait and landscape. Check the Quick guide after initial setup and manually from Settings / System & help. Confirm an OTA with the same rotation skips both setup screens. Verify Older, Newer, Latest and Chat options on a long conversation.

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
