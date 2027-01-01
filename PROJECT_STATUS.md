# Development handoff · 0.1.0-dev

Alpha.22 tunes tap handling, pull-down and edge gestures and standalone receive pacing. Verify timing and false taps with both finger and stylus on hardware.

Alpha.21 adds timed discovery, four profiles, separate archives, battery monitoring and gesture navigation. Run the alpha.21 hardware checks in docs/testing.md before treating this as stable.

Alpha.20 introduces optional pairing secrets, encrypted profile mirrors, first-use setup and unified navigation. Hardware acceptance is pending. Start with docs/testing.md. Earlier build measurements below are historical.

Phase 12 software validation and packaging. Physical gates in phases 2–4 and 12 remain open. See [acceptance checklist](docs/testing.md).

- Implemented ESPHome packages, LVGL navigation and keyboard, BLE/TCP transport, takeover, local SD journal and recovery, preference controls, RGB alerts, contacts, messaging, HA sync, dashboard, sampled monitoring and antenna tests.
- ESPHome 2026.12.3 and IDF 6.1.1 on classic ESP32. USB hardware checks compiled for ST7789V and ILI9341 with network stacks disabled at boot. The connected pasteable ST7789 YAML compiled using temporary test credentials. Build reports 70,062 bytes static RAM and 1,477,465 bytes flash in a 2,031,616-byte slot for the connected profile. Runtime heap and OTA reliability remain unmeasured.
- Both merged USB images passed esptool bootloader and app checksum verification, app digest and partition checks. Intentionally damaged copies were rejected. Extracted local ZIP contents matched the repository and validated with generated YAML and example secrets in a fresh directory.
- Previous host suites passed 10 HA simulations, one Python recovery test and three C++ executables. The user confirmed that the CYD booted after flashing and reported incorrect touch targeting. Physical verification of the calibration update and live HA deployment remain pending. Hardware check is available from Setup or via startup_page: Hardware.
- Alpha.9 introduces direct BLE messaging, monitored TCP traffic and a bounded RAM replay buffer. See [standalone behavior](docs/standalone.md). The optional HA adapter adds selective Chat import. Name and TX power are the only companion settings exposed for confirmed writes.
- Remaining enhancements include persistent replay, shared read state, named repeater attribution, active route mapping and richer radio settings. Physical validation of BLE handoff, SD worker stack, peak heap, radio writes, long traffic bursts and OTA remains pending.
- Next gate is physical CYD bring-up followed by connected testing with private settings. Do not tag stable until physical acceptance passes.

The alpha.4 update adds on-screen touch calibration, fixed arrows and a readable status/IP bar. Host calibration checks cover every combination of swapped and mirrored axes and reject bad tap sequences. The [web UI guide](docs/web-ui.md) uses the upstream MeshCore Chat sidebar on the same TCP connection. Live sidebar validation requires the user's Home Assistant instance.

Alpha.4 linked on the default ST7789 profile with example credentials. ESPHome reported 1,575,765 bytes flash and 70,682 bytes static RAM.

Alpha.5 runs touch calibration on first boot of each firmware image and preserves it across restarts. The first-boot wizard waits for completion and retries invalid tap sequences.

Alpha.7 fixes a second coordinate rotation in the LVGL input path. The calibration map now feeds final screen coordinates directly to the pointer. Host tests verify target and bottom-edge coordinates across all swapped and mirrored combinations. Physical confirmation is pending.

Alpha.8 adds the Home Assistant OS updater using local Device Builder ingress and removes pressed colors from scrolling menu rows. The default firmware linked at 1,571,509 bytes flash and 70,802 bytes static RAM. The alternate panel passed code generation. Updater host tests exercise the Device Builder protocol with mocks. An actual Home Assistant install click, build, OTA and device reboot still require a live test.

The SD archive retains messages, preferences, contacts and signal logs. Shared history is limited to observed traffic, eight replay frames and optional per-chat import. No destructive database migration or background deletion.

Alpha.10 defaults to dark portrait and Eastern time. Final ESP32 build used 1,600,329 bytes flash and 74,194 bytes static RAM. Alternate landscape source generation and host tests passed. Physical viewing, calibration, one-send HA handoff and OTA remain pending.

Alpha.11 adds queued TCP handoff and persistent dark mode and panel inversion switches. Default build passed with 21% OTA space free. Alternate panel passed code generation. Handoff unit tests passed. Live BLE recovery, panel polarity and OTA need device verification.

Alpha.12 adds menu gesture filtering. Portrait firmware linked at 1,601,817 bytes flash and 74,370 bytes static RAM. Alternate landscape source generation and host tests passed. Physical tap, release and drag checks are pending.

Alpha.13 separates chat captions from message bodies. Portrait firmware linked at 1,613,625 bytes flash and 74,370 bytes static RAM. Landscape generation and host tests passed. Check wrapping and contrast on the physical panel.

Alpha.14 adds shared BLE text queueing, repeat and ACK indicators and a first-boot guide. Portrait build used 1,615,509 bytes flash and 76,594 bytes static RAM. Alternate landscape generation and host suites passed. Repeat matching tests use a simulated encoder. Live radio echoes, TCP concurrency, runtime heap and display verification are pending.

Alpha.15 fixes blocked sends after push-only self telemetry and adds immediate send feedback and compact emoji. Host suites and alternate landscape generation passed. Portrait linked at 1,619,089 bytes flash and 77,234 bytes static RAM. Live HA traffic, radio delivery and physical display checks remain pending.

Alpha.16 reconciles temporary bubbles with archived delivery events before paging. Direct BLE sends remain local to CYD history. Host suites and alternate landscape generation passed. Portrait linked at 1,619,737 bytes flash and 77,234 bytes static RAM. Verify one received copy and one bubble on hardware.

Alpha.17 adds verified hashtag joins, BLE channel refresh, four tabs, activity rows and wake previews. Portrait linked at 1,624,545 bytes flash and 77,706 bytes static RAM. Host suites and alternate display generation passed. Simulated slot tests stub the key derivation. Check hashtag interoperability, uninterrupted HA traffic, SD activity and message wake on hardware. See docs/testing.md.

Alpha.18 adds ongoing operation feedback, swipe actions, confirmed hashtag removal and calibration reuse. Portrait linked at 1,630,905 bytes flash and 77,762 bytes static RAM. Host tests and alternate display generation passed. Verify gesture thresholds, progress readability, OTA calibration retention and companion readback on hardware.

Alpha.19 adds pull-down connectivity controls and persistent MAC/PIN overrides with YAML fallback. Host tests and alternate landscape generation passed. Portrait linked at 1,637,077 bytes flash and 77,866 bytes static RAM. Verify runtime heap with the panel open, Wi-Fi and BLE cycling, handoff, paired radio changes and HA recovery on hardware.
