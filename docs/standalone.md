# Standalone chats and the HA bridge

A tilde before the battery percentage indicates a voltage estimate for one Li-ion cell, scaled from 3.3 to 4.2 V. The radio screen shows measured mV. Local mode polls during quiet gaps, at most every two minutes. With HA connected the CYD observes existing battery and core-stat replies. Values expire after ten minutes. A missing reading is normal if the client never requests it.

## Upgrade

In Device Builder, edit only the release line under substitutions and keep your keys, panel and Wi-Fi settings.

~~~yaml
  meshcore_cyd_release: v0.1.0-alpha.22
~~~

Save, validate, then **Install → Wirelessly**. This includes the scrolling fix from alpha.8. Leave the SD card in place. Existing valid touch calibration carries over. No HA files or updater are required.

## Quick controls

Pull down about 16 pixels from the status bar and release to open quick controls. Return to the starting edge before release to cancel. Drag up to dismiss. Tap **Back** to return or the gear for Settings. A short tap on the clock still opens network details.

| Tile | Effect |
| --- | --- |
| Wi-Fi | Off disconnects HA and wireless OTA. BLE can still run locally after the normal handover delay. Re-enable here or restart. |
| Bluetooth | Off shuts down the CYD Bluetooth stack and companion TCP bridge. Wi-Fi and ESPHome can remain online. Re-enable here or restart. |
| Phone handoff | On releases the companion until you resume, even across reboots. Connect the phone in the MeshCore app. Disconnect it there before switching handoff off. Keep Bluetooth enabled for the CYD to reconnect. Timed options remain in Settings. |
| Dark mode | Changes the screen theme. |
| Quiet hours | Enables or disables the configured schedule. Set times under Notifications. |
| Companion | Find, switch, edit or forget a radio. See [pairing and recovery](bridge.md#companion-settings). |

The panel rejects power changes while a radio operation is in flight. Wait for the task to finish and tap again. Leave Wi-Fi enabled during OTA.

## Read a conversation

The sender and local date and time appear above each message. Received messages align left and your messages align right. Tap the message body for details. Outgoing radio status appears under the bubble. A radio acceptance means the companion accepted the command. A direct-message ACK confirms receipt.

Common faces, hearts, thumbs, flames, checks and the satellite dish use small monochrome icons. Some symbols appear as text, [emoji] or ?. The radio and SD archive retain the original text.

## Send from a connected terminal

Tap **Write**, type and tap **Send**. The CYD queues the text directly on its BLE bridge. HA stays connected over TCP. The optional adapter is unnecessary for sends. The CYD does not submit a second copy through the HA API.

The latest accepted draft appears immediately as **Queued for radio**. **Sent** means the companion accepted it. **Repeated** requires a matching transmission heard back. **Queue timed out** means the CYD never dispatched it. For **Unconfirmed**, check the other end before resending.

The preview and saved message share one bubble. The CYD scans history newest first and tracks the last eight delivery receipts per journal to hide earlier send states across page boundaries. The raw SD journal and JSONL export still contain separate status events. No card cleanup is needed.

The queue holds three waiting messages in RAM. A direct message can have one pending acknowledgment at a time. A full queue or unavailable radio leaves the draft in place. Waiting entries expire after 15 seconds. Unsent entries fail on disconnect. An interrupted transmission has unknown delivery and is never automatically retried.

- **Sent** with a green check means the companion accepted your message for transmission.
- **Repeated** adds a second green check when the CYD hears a matching channel packet with a nonempty flood path. It watches the last three accepted local channel sends for 60 seconds. The radio must supply channel information and a complete raw receive event. A missed copy, long packet or unavailable channel information can leave only Sent visible. A repeat gives no proof that a particular person read the message.
- **ACK received** identifies a matching direct-message acknowledgment. **Sent / No ACK** means the companion accepted the direct message but the acknowledgment window expired. **Submitted** and **Unconfirmed** have no green check.

## Channels and wake previews

- **Search** filters saved names, including partial names. Tap **All** to clear it. **Refresh channels** reads slot names directly over BLE with or without HA. The scan can take several seconds. It has its own button and requires no adapter.
- **+ Join** starts with # already entered. Type **1** for **#1**, tap **Next**, check the name, and choose **Join channel**. A search with no match offers to use the search term. The exact case matters. Use 1–30 printable ASCII characters after #, without spaces or additional # characters.
- A matching channel opens without a write. Otherwise the CYD checks up to 32 slots, skips slot zero and occupied slots, rereads the free slot, writes once and verifies the result. If verification fails, refresh before trying again. The CYD never automatically retries a write. Anyone with the hashtag can derive the same channel key. Use the companion app for private keys.
- The radio stores the new channel. HA may retain a cached list until its next refresh. Existing SD history is indexed by slot, so a previously used slot may contain older messages.
- **Wake channel** defaults to on. A saved off setting survives OTA. Change it in **Settings / Notifications**. Eligible incoming messages wake an unlocked screen with a 12-second sender and text preview. **Open** enters the thread and **Dismiss** returns to the prior screen. While editing, only Dismiss appears to protect the draft. Mute and quiet hours suppress waking. Locking the terminal hides preview content.

## Swipe actions and progress

Swipe a row left by about a quarter of the portrait screen, lift and tap **Settings** or the red action. Tap **X** to close. Dragging vertically scrolls without selecting the row.

- **Chats → Clear** deletes the local message journal after confirmation. A joined channel stays in Channels and future traffic can create a new conversation.
- **Channels → Leave** removes a hashtag from the companion after confirmation. It affects all clients. It preserves local history under **Settings / Messages & storage / SD archive → Browse chats by size**. Public and custom key channels cannot be removed this way.
- **Contacts** lists people and nodes. Channels have their own tab. Use **Refresh channels** after changes from another client. The CYD remembers which slots were empty across restarts. HA may have its own cached directory.

The activity line and task label cover searches, page loads, BLE operations, sends, SD actions and optional HA requests. Channel scans show the current slot and the total when available. An HA update can be a general status report. Check the result in HA if the request times out. Avoid repeating an unconfirmed command.

Unconfigured devices open pairing after calibration. Find the guide in Settings / System & help. In a conversation, Older and Newer move one page at a time. Latest jumps to the newest page. Chat options opens search, mute, pin and export controls. The side arrows scroll within the current page.

## Verify Public and #test

1. Use a radio running Bluetooth Companion firmware. Disconnect the phone and check the BLE link by tapping the status bar. The radio can have only one active BLE client.
2. Without an HA IP, directory sync starts as soon as BLE is ready. With an HA IP set, the CYD gives HA 15 seconds to reconnect before reading the inbox locally. **Local** means the CYD can read the queue. With **HA**, the terminal watches messages retrieved by the HA integration. If that client is idle, choose **Settings / Mesh settings → Local mode / pause HA** and confirm. **Settings / Mesh settings → Resume HA connection** allows it back. The pause also ends on reboot.
3. Open **Channels**. Check the companion is already joined to the desired channels using the correct keys. The terminal reads up to 32 slot names. The fallback label for slot zero is Public. Other unknown slots show a number. Only a confirmed hashtag join writes an empty slot.
4. Set **Chats** to **All** and have a different radio send a new message on each channel. Channel authors need no contact entry. A conversation appears after a message arrives. Use **Channels → select channel → Write** to start one. The radio must decode the traffic. Other people's private messages, undecryptable packets and traffic already drained by another client are unavailable.
5. Send to another radio with HA connected, then check the HA TCP connection and verify the receiving radio got only one copy. A valid time must be available from HA or the companion.

## Shared history limits

- HA continues to drain the inbox when connected. Local sends use the BLE queue independently of HA Chat, so the browser may not show a copy of a CYD-originated text.
- Standalone mode consumes the companion queue, including previously pending frames. Leaving the CYD connected can change which messages another client sees. Only the latest eight consumed frames stay in RAM for a returning TCP client. They are served on the client's next queue reads. Older, overwritten or rebooted frames cannot replay. The SD archive is independent of this buffer. A phone connecting directly cannot access that buffer.
- **Chat options → Import recent HA chat** requires the updated optional adapter and MeshCore Chat. It copies up to eight recent visible messages for that conversation. Independently recorded timestamps, names, statuses or reconnects can produce duplicates. There is no complete database or read-state synchronization.
- The local four-record cache is temporary without a writable SD card. Large directory bursts may skip contact updates while the worker is busy. Use **Channels → Refresh channels** after the burst. Check **Settings / Messages & storage / SD archive** for write errors.

## Find things on the screen

| Goal | Where to tap |
| --- | --- |
| Find a message | Chats → Search, or conversation → Chat options → Search this conversation. Results match name, sender or text with ASCII case folding. Global results are grouped by journal with newest first inside each. |
| Narrow the conversation list | Cycle All, Favorites, Direct, Channels, Unread, Pinned and Muted |
| Browse storage | Settings / Messages & storage / SD archive → Browse chats by size. Select a chat to export or clear. Clearing permanently removes its local journal after confirmation. |
| See repeaters and routes | Settings / Mesh settings → Refresh repeater list in Local mode, or Settings / Mesh settings → Repeaters. New advertisements can populate the directory. Open a profile → View cached route. Hop hashes can be ambiguous. This uses known contacts and passive discovery, without broadcasting a network-wide probe. |
| Inspect traffic | Settings / Signal & activity / Network activity shows session counters and 12 one-minute buckets. Recent packets holds six entries. |
| Check signal | Settings / Signal & activity → RSSI & SNR graphs. Up to 24 samples per page, newest on the right. Sampling needs valid time, a writable SD and RSSI reports. Open Values for numbers. |
| Configure the companion | In Local mode open Settings / Companion & radio. Rename or select TX power, tap Proposed and confirm. The CYD reads back the setting. Prior values are available during this session. Verify the result before continuing. Other radio settings use phone takeover. |
