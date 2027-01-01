# Archive, backup and recovery

The original companion keeps the existing archive. Other radios use separate subdirectories under /meshcore named with a 16-digit hexadecimal identifier derived from the BLE address. Unpaired operation uses /meshcore/unpaired. Reusing a profile slot does not reuse another chat directory. Older mixed histories cannot be split retroactively. Keep the full folder when backing up.

Use an existing FAT32 card with a backup. The terminal never formats media. The card and exports contain **readable conversations, contact information and routes**. Protect them physically. Distribute neither the backup nor the exported files. Only pass public metadata into the sync API. This storage layer has no need for the BLE PIN, radio private key, Wi-Fi credentials or channel secrets.

## Bring-up

1. With power off, insert the 16 GB card. Check SPI3 wires in [storage.yaml](../packages/storage.yaml). GPIOs 18, 23, 19 and 5 carry CLK, MOSI, MISO and CS. The display must use SPI2. The storage host runs at 10 MHz.
2. In Home Assistant check **SD Mounted**, **SD Status**, **SD Total**, **SD Free** and **SD Errors**. A failed mount retries in 30 seconds. An attached card is polled every 15 seconds. There is no independent physical card-detect switch. A missing card and an unreadable FAT volume can give the same mount error.
3. Press **SD Self Test** once on writable media. The test exclusively creates `meshcore/verify.tmp`, writes and reads one checked sector, then removes that test file on success. If the file already exists, inspect it on a backup first. Test status can be replaced by the next capacity check.
4. Receive a new message, check the message and unread counters, restart and verify persistence. Test simultaneous display, touch, radio and SD use. Watch free heap, **SD Worker Minimum Stack Free**, button response and errors under load.
5. Before removal press **SD Unmount** and wait for **Unmounted**. An unmount failure requires recovery with the device powered down. Insert the card and press **SD Remount**. A deliberate unmount lasts until remount or reboot.

## Format and limits

The installed ESPHome 2026.12.3 distribution exposes storage and filesystem abstractions without a native SD SPI driver. The local external component uses the [ESP-IDF FAT VFS](https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-reference/storage/fatfs.html) and a dedicated low-priority worker. The ESPHome loop enqueues up to four requests without waiting. One reply and one stats snapshot cross back. A request returning true means queued, not durable. Storage errors include rejected requests. The worker has a 9 KiB stack. Actual headroom must be measured on the board.

- `meshcore/messages/<hash>.mc1` holds one journal per stable channel slot or public key. `meshcore/contacts/<hash>.mc1` holds cached metadata. Filenames are CRC32 lookup keys. The original key is checked when accessing a conversation. A collision blocks writing the mismatched file. A changed channel in the same slot can share its predecessor's history.
- Every aligned 512-byte sector includes the full record, preference bits, count, read watermark, unread count, ten recent event IDs, format signature and CRC32. The latest valid sector doubles as the index. **SD Rebuild** reconstructs totals from the tails without rewriting history. Read and preference changes append checkpoints only when needed. Deeper damage can leave totals overstated.
- The list returns four recent items at a time with pinned items first. Deep pages rescan directories and old history can take longer. RAM stays bounded. Deduplication checks the last ten nonzero IDs per journal and a four-record volatile cache. Replays outside this window can duplicate records.
- No card or a failed write leaves a rolling four-record cache for live activity. Unsaved entries disappear with eviction or restart. They are never silently replayed onto replacement media. No worker is available if the ESP32 cannot allocate its queues and stack. Resolve **Insufficient RAM** before deploying.
- `meshcore/logs` stores requested statistics, antenna sessions and diagnostics. New nonessential samples stop at 90% usage. Status warns at 80% and 90%. The default reserve is 64 MiB, checked on sampled capacity. At the reserve, archive writes including new read checkpoints stop. Free space by backing up and archiving selected files offline.
- Configurable visibility periods are 365 days for read channel traffic, 90 for statistics and 7 for diagnostics. Zero disables the cutoff. Accurate filtering requires a valid clock. The archive deliberately retains older bytes for export. There is no automatic pruning or direct-message expiration. Antenna sessions and contacts are retained. A confirmed clear removes the selected message journal, including its read state, with no undo. Contact metadata remains.
- The exporter writes newest-first JSON Lines into `meshcore/exports`, one file per selected journal and timestamp. Treat interrupted exports as partial. For very large journals or damage use the offline tool. FAT32 is not transactional. Aligned writes and checksums limit the impact of interruptions but cannot prevent volume damage.

## Back up and restore

Safely unmount, copy the complete **meshcore** directory to a protected computer and verify the copy. Run the read-only tool on that copy. It streams checked sectors newest first within each file, reports skipped damage on stderr and can include read/preference checkpoints. Redirect to a **new** filename outside the backup.

~~~sh
python tools/recover_storage.py backup/meshcore > recovered.jsonl
python tools/recover_storage.py backup/meshcore/messages/01234567.mc1 --checkpoints > audit.jsonl
~~~

To restore, power off and copy the original binary directory to a prepared FAT32 card with no conflicting data. Keep the previous card intact until counts and conversations are verified. JSON Lines is an export format only. If a journal contains only a torn first sector or no valid checkpoint, the device refuses to append. Preserve the damaged file separately, restore a healthy copy if available, then remount. Perform any filesystem repair on a clone.

## Validation

Run the host checks against a new temporary file. The C++ test intentionally corrupts its own fixture. Never provide a real journal as its argument.

~~~sh
c++ -std=c++17 tests/storage.cpp -o storage-test
./storage-test /tmp/meshcore-fresh-fixture.mc1
python tests/storage_recovery.py
~~~

These exercise record integrity, duplicate suppression, read state, flags, expiry, partial writes and recovery. They do not exercise IDF drivers, filesystem durability on physical media or concurrent BLE, display and card traffic.
