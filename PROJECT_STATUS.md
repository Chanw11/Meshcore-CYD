# Development handoff · 0.1.0-dev

Phase 12 software validation and packaging. Physical gates in phases 2–4 and 12 remain open. See [acceptance checklist](docs/testing.md).

- Implemented ESPHome packages, LVGL navigation and keyboard, BLE/TCP transport, takeover, local SD journal and recovery, preference controls, RGB alerts, contacts, messaging, HA sync, dashboard, sampled monitoring and antenna tests.
- ESPHome 2026.12.3 and IDF 6.1.1 on classic ESP32. USB hardware checks compiled for ST7789V and ILI9341 with network stacks disabled at boot. The connected pasteable ST7789 YAML compiled using temporary test credentials. Build reports 70,062 bytes static RAM and 1,477,465 bytes flash in a 2,031,616-byte slot for the connected profile. Runtime heap and OTA reliability remain unmeasured.
- Both merged USB images passed esptool bootloader and app checksum verification, app digest and partition checks. Intentionally damaged copies were rejected. Extracted local ZIP contents matched the repository and validated with generated YAML and example secrets in a fresh directory.
- Previous host suites passed 10 HA simulations, one Python recovery test and three C++ executables. The user confirmed that the CYD booted after flashing and reported incorrect touch targeting. Physical verification of the calibration update and live HA deployment remain pending. Hardware check is available from Setup or via startup_page: Hardware.
- HA owns incoming messages. Offline use is cache only. A protocol broker with response correlation and safe replay is required before standalone sending or draining. Active radio configuration, channel writes, contact removal and repeater administration are outside the CYD adapter. Supported ranges, backup, authorization and verified rollback are not established by this adapter.
- Remaining enhancements include resolved route diagrams, inactivity filters, per-repeater attribution, and richer long-term plots. Channel tests require decoded channel metadata. No identity-authorized smart home responder is enabled. Archive retention filters visibility without auto-deletion. Read [storage constraints](docs/storage.md) and [HA limitations](docs/home_assistant.md).
- Next gate is physical CYD bring-up followed by connected testing with private settings. Do not tag stable until physical acceptance passes.

The alpha.4 update adds on-screen touch calibration, fixed arrows and a readable status/IP bar. Host calibration checks cover every combination of swapped and mirrored axes and reject bad tap sequences. The [web UI guide](docs/web-ui.md) uses the upstream MeshCore Chat sidebar on the same TCP connection. Live sidebar validation requires the user's Home Assistant instance.

Alpha.4 linked on the default ST7789 profile with example credentials. ESPHome reported 1,575,765 bytes flash and 70,682 bytes static RAM.

Alpha.5 runs touch calibration on first boot of each firmware image and preserves it across restarts. The first-boot wizard waits for completion and retries invalid tap sequences.

Alpha.7 fixes a second coordinate rotation in the LVGL input path. The calibration map now feeds final screen coordinates directly to the pointer. Host tests verify target and bottom-edge coordinates across all swapped and mirrored combinations. Physical confirmation is pending.

Alpha.8 adds the Home Assistant OS updater using local Device Builder ingress and removes pressed colors from scrolling menu rows. The default firmware linked at 1,571,509 bytes flash and 70,802 bytes static RAM. The alternate panel passed code generation. Updater host tests exercise the Device Builder protocol with mocks. An actual Home Assistant install click, build, OTA and device reboot still require a live test.

The SD card keeps CYD-side message journals, unread and conversation flags, cached contacts, antenna sessions and sampled statistics. Exports can be read off-device. It does not mirror the entire MeshCore Chat database. Live send and receive still depend on Home Assistant. Common gaps include standalone messaging, richer route and signal views, repeater attribution and settings workflows. Long-run storage, BLE recovery and OTA behavior require testing on hardware.
