# Development instructions

Preserve the single-host TCP allowlist and disabled listener when HA IP is absent. Validate the Device Builder add-on without the optional pairing secrets. Keep Back and Home fixed on menus and reserve status colors for connectivity in dark mode.

Start with README.md, PROJECT_STATUS.md and docs/architecture.md. Follow docs/testing.md using requirements-dev.txt. Keep ESPHome YAML primary, native components where practical and C++ isolated under components. Preserve ESP-IDF, two OTA slots, bounded memory, exclusive radio queue ownership across TCP and standalone modes and offline navigation.

Never commit secrets, logs, dumps, firmware images or user archives. Use placeholder secrets locally for checks. Never flash hardware, format storage, overwrite companion radio data or perform destructive operations without explicit approval. Keep the bridge license. Verify both displays and API field parity after changes. Record simulated, linked and physical results separately. Update documentation and changelog, check staged files, commit and push verified milestones to the existing origin. Reserve semantic stable tags for tested releases.

## Touchscreen feedback rule

Every action that can take time must acknowledge the tap immediately, show the current task with a moving activity indicator or real measured progress, and show the result, rejection or timeout. Track actual work through the radio, storage or HA callback. Never claim success from queue admission. Keep feedback nonblocking and protect gestures from triggering destructive actions. Test delayed and failed operations as well as success.

When preparing a public version, follow docs/updates.md. Keep the project version and pinned installer tag in sync, then publish the GitHub Release after validation.
