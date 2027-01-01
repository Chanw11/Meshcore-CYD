# Firmware updates

For the standard Device Builder setup, edit meshcore_cyd_release in your existing CYD YAML and choose **Install → Wirelessly**. An ESPHome HTTP update entity can download a prebuilt image. Building with your own YAML and secrets uses Device Builder.

## Optional Home Assistant updater

Home Assistant checks GitHub for published versions, including alphas. When you press **Install**, it asks the ESPHome Device Builder app to build and wirelessly install the selected version of your existing device YAML. The updater changes only meshcore_cyd_release. Your Wi-Fi settings, generated keys, companion settings and board options stay in your config.

## One-time setup

This installer uses Home Assistant OS with the ESPHome Device Builder app and its WebSocket API. Your CYD must already report a Firmware version sensor from alpha.6 or later. You can use the updater to install alpha.8 without first updating manually.

1. Get the **MeshCore-CYD-HA-Updater.zip** asset on the [alpha.8 release](https://github.com/Chanw11/Meshcore-CYD/releases/tag/v0.1.0-alpha.8). Extract it into Home Assistant's /config. It installs custom_components/meshcore_cyd_updater and replaces packages/meshcore_cyd_updates.yaml. If you previously renamed or customized that package, replace that copy and avoid loading both.
2. If you already enabled YAML packages, leave configuration.yaml as is. Otherwise add the following once, under your existing homeassistant block if present.

   ~~~yaml
   homeassistant:
     packages: !include_dir_named packages
   ~~~

3. Check the Home Assistant configuration, then restart. Sign in as an administrator and go to **Settings → System → Updates → MeshCore CYD firmware → Install**. Device Builder shows the build and upload log. The update clears after the CYD reports the new version. Existing calibration survives normal OTA updates.

The defaults use the standard ESPHome app, meshcore-cyd.yaml and sensor.meshcore_cyd_firmware_version. If your app or device uses a different name, adjust addon_slug, configuration and version_entity at the top of the package. If you change the sensor, also adjust the template references to it. The YAML must use the GitHub-backed installer with both references linked to meshcore_cyd_release. Refresh the GitHub release sensor from Developer Tools if you do not want to wait for its hourly check.

The installer verifies the public release, signs into the local app through Supervisor ingress as the administrator who clicked Install, and checks for conflicting Device Builder jobs and YAML edits. It does not require a GitHub token, a new Device Builder password or a public Device Builder port. Each install is explicit. If a build fails, the selected tag stays in the YAML for a retry. If the CYD disconnects during the update, Device Builder may hold the approved OTA until it reconnects. Check that app's queue before retrying if Home Assistant loses the job connection or times out.

## Manual fallback

In Device Builder, set meshcore_cyd_release to the release tag and choose **Install → Wirelessly**. This is also the update path for standalone Device Builder or if your HA version lacks the Supervisor or template update APIs. The previous notification-only package is available in [alpha.7](https://github.com/Chanw11/Meshcore-CYD/blob/v0.1.0-alpha.7/home_assistant/packages/meshcore_cyd_updates.yaml).

## Publish a new project version

Set meshcore_cyd_version in firmware.yaml and advance meshcore_cyd_release in both installer YAML files. Validate the exact Git tag before publishing a GitHub Release. Mark alpha, beta and release-candidate builds as prereleases. Tags without published releases do not notify users. Release assets must never include images compiled from private secrets.
