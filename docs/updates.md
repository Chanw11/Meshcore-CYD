# Firmware update notifications

ESPHome Device Builder owns the CYD build and install. The Home Assistant update entity reports the installed MeshCore CYD release and checks GitHub for newer published alpha, beta, release-candidate and stable versions. It does not download a firmware binary.

## Enable the update entity

1. Install MeshCore CYD alpha.6 or newer with the [Device Builder add-on](../device-builder-add-on.yaml). The new firmware provides the Firmware version sensor. Keep your existing ESPHome credentials and companion settings.
2. Copy [meshcore_cyd_updates.yaml](../home_assistant/packages/meshcore_cyd_updates.yaml) to your Home Assistant packages directory, normally /config/packages. If YAML packages are new to your setup, enable them once in configuration.yaml. Merge under the existing homeassistant key if you already have one.

   ~~~yaml
   homeassistant:
     packages: !include_dir_named packages
   ~~~

3. Run Home Assistant's configuration check and restart. Look for **MeshCore CYD firmware** under **Settings → System → Updates** when a release is available. You can also find it as update.meshcore_cyd_firmware in **Developer Tools → States**. If you renamed the firmware version sensor or use another node name, edit both references to sensor.meshcore_cyd_firmware_version in the update package.

The update package needs an internet connection from Home Assistant to GitHub. It checks once an hour without a GitHub token. A device that is offline or has firmware older than alpha.6 cannot report its version. The entity ignores drafts, bare tags and versions older than the installed firmware.

## Install a reported release

Open the update's release notes. In Device Builder, change the one meshcore_cyd_release value under substitutions to the published tag, then choose **Install → Wirelessly**. Device Builder fetches the matching YAML and components, compiles with the private local settings and uses the existing encrypted OTA connection. After reboot, the update entity reads the CYD's new version.

## Publish a new project version

Set meshcore_cyd_version in firmware.yaml and advance meshcore_cyd_release in both installer YAML files. Validate the exact Git tag before publishing a GitHub Release. Mark alpha, beta and release-candidate builds as prereleases. Tags without published releases do not notify users. Release assets must never include images compiled from private secrets.
