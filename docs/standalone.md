# Standalone chats and the HA bridge

## Upgrade

In Device Builder, edit only the release line under substitutions and keep your keys, panel, MAC, PIN and Wi-Fi settings.

~~~yaml
  meshcore_cyd_release: v0.1.0-alpha.13
~~~

Save, validate, then **Install → Wirelessly**. This includes the scrolling fix from alpha.8. Leave the SD card in place. Calibrate once on the new build. No HA files or updater are required.

## Read a conversation

The sender and local date and time appear above each message. Received messages align left and your messages align right. Tap the message body for details. Outgoing radio status appears under the bubble. A radio acceptance means the companion accepted the command. A direct-message ACK confirms receipt.

## Send from a connected terminal

The companion uses one BLE command stream. Many responses carry a status without a request ID. To keep each response with its caller, the CYD sends via HA when the optional adapter is active. With a TCP client and no recent adapter heartbeat, the current firmware pauses TCP for a direct send. BLE normally stays connected. A stalled HA command can trigger a BLE reconnect to clear ambiguous responses.

Open Channels, tap Find, enter the channel name, and choose a result. The list searches saved companion channels. Configure new channel keys on the companion. The three most recent search terms appear as shortcuts until restart.

Tap Write, enter the message and tap Send. If HA holds TCP and the adapter heartbeat is missing, choose Pause HA & send. The CYD asks the radio to initialize, attempts the message once and reopens TCP access after the command. Allow time for HA to reconnect. Back to draft cancels before submission. The progress screen shows the current stage and elapsed seconds. While waiting for HA, the bridge finishes pending replies and pauses new commands. After 15 seconds without a required response it reconnects BLE before starting a fresh session. Any send already in flight from HA can have an unknown result. A 60-second timeout before submission returns to the saved draft. Check the thread for radio acceptance before trying again.

## Verify Public and #test

1. Use a radio running Bluetooth Companion firmware. Disconnect the phone and check the BLE link by tapping the status bar. The radio can have only one active BLE client.
2. With no HA TCP connection, wait for the 15-second grace period and directory sync. **Local** means the CYD can read the queue. With **HA**, the terminal watches messages retrieved by the HA integration. If that client is idle, choose **More → Mesh & radio → Local mode / pause HA** and confirm. **More → Mesh & radio → Resume HA connection** allows it back. The pause also ends on reboot.
3. Open **Channels**. Check the companion is already joined to the desired channels using the correct keys. The terminal reads up to 32 slot names. The fallback label for slot zero is Public. Other unknown slots show a number. It never creates or overwrites channel keys.
4. Set **Chats** to **All** and have a different radio send a new message on each channel. Channel authors need no contact entry. A conversation appears after a message arrives. Use **Channels → select channel → Write** to start one. The radio must decode the traffic. Other people's private messages, undecryptable packets and traffic already drained by another client are unavailable.
5. For a direct send without the optional adapter, wait for **Local**. A valid clock must be available from the companion or HA. Tap **Write** or **Quick reply**. The terminal records separate status events. Radio acceptance or submission does not prove delivery. Direct ACKs match the expected identifier. A timeout is unconfirmed. No automatic resend occurs.

## Shared history limits

- The TCP client has exclusive command access while connected. The CYD watches supported received text and outgoing text commands without polling concurrently. The optional [HA adapter](home_assistant.md) also enables touchscreen sends during an active HA session.
- Standalone mode consumes the companion queue, including previously pending frames. Leaving the CYD connected can change which messages another client sees. Only the latest eight consumed frames stay in RAM for a returning TCP client. They are served on the client's next queue reads. Older, overwritten or rebooted frames cannot replay. The SD archive is independent of this buffer. A phone connecting directly cannot access that buffer.
- **Tools → Import recent HA chat** requires the updated optional adapter and MeshCore Chat. It copies up to eight recent visible messages for that conversation. Independently recorded timestamps, names, statuses or reconnects can produce duplicates. There is no complete database or read-state synchronization.
- The local four-record cache is temporary without a writable SD card. Large directory bursts may skip contact updates while the worker is busy. Run **Channels → Sync** in Local mode to refresh after the burst. Check **More → Settings → SD archive** for write errors.

## Find things on the screen

| Goal | Where to tap |
| --- | --- |
| Find a message | Chats → Find, or conversation → Tools → Search this conversation. Results match name, sender or text with ASCII case folding. Global results are grouped by journal with newest first inside each. |
| Narrow the conversation list | Cycle All, Favorites, Direct, Channels, Unread, Pinned and Muted |
| Browse storage | More → Settings → SD archive → Browse chats by size. Select a chat to export or clear. Clearing permanently removes its local journal after confirmation. |
| See repeaters and routes | More → Mesh & radio → Refresh repeater list in Local mode, or More → Mesh & radio → Repeaters. New advertisements can populate the directory. Open a profile → View cached route. Hop hashes can be ambiguous. This uses known contacts and passive discovery, without broadcasting a network-wide probe. |
| Inspect traffic | More → Network activity shows session counters and 12 one-minute buckets. Recent packets holds six entries. |
| Check signal | More → Signal & stats → RSSI & SNR graphs. Up to 24 samples per page, newest on the right. Sampling needs valid time, a writable SD and RSSI reports. Open Values for numbers. |
| Configure the companion | In Local mode open More → Mesh & radio → Radio. Rename or select TX power, tap Proposed and confirm. The CYD reads back the setting. Prior values are available during this session. Verify the result before continuing. Other radio settings use phone takeover. |
