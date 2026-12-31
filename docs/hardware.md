# CYD hardware

Verify PCB and display markings, flash size and wiring before installation. Dual USB alone does not identify the controller. The default assumes classic ESP32, 4 MiB flash, no PSRAM and 320 × 240 landscape. Select ESP32-2432S028-7789 for ST7789V or ESP32-2432S028 for ILI9341. LVGL rotation is 90 or 270. The two 0x1F0000 OTA slots leave 64 KiB for NVS. Changing layout requires a reviewed wired install.

| Peripheral | Expected pins |
|---|---|
| Display SPI2 | CLK14 MOSI13 CS15 DC2. Preset supplies CS/DC. Write only, GPIO12 unused |
| Backlight | 21 PWM |
| XPT2046 software SPI | CLK25 MOSI32 MISO39 CS33 IRQ36 |
| SD SPI3 | CLK18 MOSI23 MISO19 CS5, FAT32 SDHC with 512-byte sectors |
| Active-low RGB | Red 4, green 16, blue 17 |
| LDR | ADC1 GPIO34, assumes voltage falls in brighter light |

Temporarily set calibrate_touch to "true" and rebuild. Tap just inside all four corners and record raw coordinates from WARN serial logs. Enter measured limits in packages/hardware.yaml and adjust swap_xy and mirror settings. Verify corners and center, then disable calibration logging. Check LDR voltage in light and shade before enabling automatic brightness.


## Calibrate from the touchscreen

Open **Setup → Display & quiet hours → Calibrate touch**. Tap and release each green target. The wizard measures raw coordinates, detects swapped or inverted axes and saves valid calibration in flash. If the taps look invalid or the wizard times out, it restores the previous mapping.

If the current touch mapping prevents menu navigation, press **Calibrate touch** on the CYD's ESPHome device page in Home Assistant. To start at boot, set touch_calibrate_on_boot to "true" under substitutions in the device YAML and reinstall. Set it back to "false" before your next update so future boots use your saved calibration. Recalibrate if you change the display rotation.

The up and down arrows scroll within the current list. Chat history still uses **Newer** and **Older** to load separate pages from storage.
