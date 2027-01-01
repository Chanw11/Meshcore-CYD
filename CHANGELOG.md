# Changelog

## 0.1.0-alpha.22

- A short downward pull opens quick controls. Drag back to the top before releasing to cancel.
- Small finger movements stay on the original button. Faster stylus taps register and post-scroll lockout is shorter. A swipe from the left edge flashes a back arrow for 100 ms.
- Standalone devices without an HA IP skip the 15-second reconnect wait. The CYD reads the directory and queued messages faster when storage has room. HA retains inbox priority when configured.
- Chat list updates are batched at 200 ms during bursts. Physical timing still needs verification.

Change `meshcore_cyd_release` to `v0.1.0-alpha.22` in Device Builder and install wirelessly. Keep the other settings.

## 0.1.0-alpha.21

- Find nearby companion candidates without erasing your pairing. Disconnect your phone, pull down, choose **Companion / Find companion** and confirm the 12-second scan. This briefly releases an idle radio and interrupts the MeshCore TCP bridge. Verify the MAC, then tap Back to test reconnection without saving.
- Save up to four companion profiles with individual HA addresses and separate SD chat histories. Forget device keeps chat history, the HA IP and the system Bluetooth bond.
- Drag quick controls down or up, watch Wi-Fi and Bluetooth buttons show progress, and swipe right to go back. The rounded square returns to Chats.
- Choose a text size in **Settings / Display & touch**. Home shows all unread messages and Channels shows channel unread counts. Estimated battery appears when the radio provides a recent voltage sample.
- Reduce redundant screen redraws and reuse the navigation and status bars. Hardware timing and interoperability still need testing.

Set `meshcore_cyd_release: v0.1.0-alpha.21` in Device Builder and choose **Install / Wirelessly**. Keep the rest of your YAML.

## 0.1.0-alpha.20

- Enter the companion MAC, six-digit PIN and HA IPv4 on the touchscreen. No additional ESPHome secrets are required. A blank IP disables the TCP bridge.
- Save on the CYD with an encrypted copy on a mounted SD card. Existing touchscreen pairs survive OTA.
- Pull down for the settings gear. Back and Home stay at the bottom. The clock and connection icons remain visible during progress updates. Dark mode uses monochrome controls.

Upgrade in Device Builder by setting `meshcore_cyd_release: v0.1.0-alpha.20` and choosing Install / Wirelessly. Keep your existing Wi-Fi, API and OTA settings. Have your three old values handy for first setup if you used YAML only. Physical verification is pending.

## 0.1.0-alpha.19

- Pull down from the clock for Wi-Fi, Bluetooth, phone handoff, dark mode, quiet hours and Companion. More > Quick controls opens the same panel.
- Edit BLE MAC and BLE PIN under More > Radio > Companion. Save and confirm a restart to switch radios. Restore YAML settings returns to the Device Builder defaults.
- Wi-Fi and Bluetooth return to on after restart. Manual phone handoff remains active until resumed.

## 0.1.0-alpha.18

- Show an animated activity line and the current task in the header. Channel scans report slot numbers. SD operations report completion from the worker.
- Swipe left on Chats or Channels for Settings and Clear or Leave. Destructive actions require confirmation.
- Keep channels out of Contacts. Leave verifies a hashtag before removing it from the companion, then reads the slot back. Clear deletes local history only.
- Reuse valid calibration across firmware updates and skip the automatic guide after setup.

## 0.1.0-alpha.17

- Join a hashtag from Channels > + Join. For #1, enter 1 after the prefilled #, tap Next and confirm Join channel. A matching channel opens without another write.
- Search saved names, refresh directly from BLE, and see unread counts, times and message previews. Chats, Channels, Contacts and More have dedicated tabs.
- Wake channel defaults to on. A sleeping unlocked display shows a message card for 12 seconds. Saved settings, mute and quiet hours still apply.
- Home Assistant keeps its TCP connection and inbox ownership during normal channel operations. No new integration or automation is required.

## 0.1.0-alpha.16

- Remove the extra outgoing bubble that could remain after a send was saved.
- Combine accepted and repeated or acknowledged states before paging through history. Keep the original SD journal and exports intact.
- Keep delivery updates from shifting older pages and ignore late keyboard submits after leaving the editor.
- Show Sent / No ACK when a direct message was accepted but no acknowledgment arrived.

## 0.1.0-alpha.15

- Prevent Home Assistant self-telemetry requests from blocking queued CYD messages.
- Show the latest queued message immediately and refresh its result in the open chat. Include the reason when a send fails.
- Draw common emoji as monochrome icons. Simplify punctuation and use text substitutes for unsupported symbols without changing radio or archive data.

## 0.1.0-alpha.14

- Queue touchscreen texts alongside HA commands without an additional integration or planned disconnection.
- Show separate green checks for companion acceptance and an observed channel repeat. Track direct ACKs by ID.
- Replace unlabeled history arrows and Tools with named controls. Add a quick guide after calibration and under More.

## 0.1.0-alpha.13

- Place sender and local timestamp above the message bubble and delivery status below it. Use 12 px captions and 14 px body text.
- Size short bubbles to fit their content and wrap longer messages within the conversation pane.

## 0.1.0-alpha.12

- Cancel menu taps on drag, scroll or retargeting. Ignore release bounce and short pressure dropouts.
- Defer automatic list refresh during a press. Preserve direct keyboard and calibration input.

## 0.1.0-alpha.11

- Wait for a TCP command boundary during a one-send pause. Handle partial frames, continuous passive traffic and stale reply counters. Show progress and preserve the draft on timeout.
- Add persistent Dark mode and Invert colors controls under More. Use black surfaces and explicit label colors. Show the installed firmware version when tapping the clock.

## 0.1.0-alpha.10

- Default to portrait with a black background, dark keyboard, three navigation tabs and orientation-aware calibration.
- Show 12-hour Eastern time with daylight saving. Keep original message timestamps in storage.
- Add channel name search, recent searches and unread activity. Offer a one-send HA pause with automatic TCP access restoration and draft recovery.

## 0.1.0-alpha.9

- Receive companion traffic directly, including channel senders outside the contact list. Mirror existing TCP traffic and run a serialized BLE client while HA is disconnected.
- Add standalone sends, direct-message ACK tracking, eight-frame offline replay and optional recent Chat imports.
- Add message search, chat filters, archive browsing by size, signal charts, activity counters, repeater directory refresh and cached route diagrams.
- Add confirmed name and TX power edits with companion readback. Keep Device Builder installs manual by default.

## 0.1.0-alpha.8

- Added administrator-initiated Home Assistant installs via the local ESPHome Device Builder app.
- Removed pressed colors from scrollable rows to prevent a flash of color when starting a drag.

## Earlier alpha releases

- Integrated authenticated MeshCore BLE, one trusted TCP client, phone takeover and encrypted ESPHome API and OTA.
- Added LVGL terminal, filtered contacts and conversations, bounded SD archive, recovery tools, screen controls and configurable notifications.
- Added HA adapter, dashboard, optional phone alerts, stale-sync send guard, sampled packets and channel antenna comparisons.
- Added calibration logs, configurable startup tab and pulse counts, host tests and hardware acceptance guide.
- Added a live hardware check, pasteable Device Builder packaging and offline USB image verifier.
- Added a public GitHub-backed Device Builder configuration with a pinned package and external components.
- Renamed BLE settings and status entities to use model-neutral companion terminology.
- Added four-point touch calibration, fixed scroll arrows and alternating connection and IP readouts.
- Documented the ready-made MeshCore Chat sidebar and how it shares the Home Assistant bridge.
- Made touch calibration open automatically once per firmware image, with retries for missed targets.
- Exposed the firmware release in ESPHome and added an optional Home Assistant update entity for GitHub releases.
- Fixed rotated touch hit testing by feeding calibrated display coordinates directly to LVGL.
