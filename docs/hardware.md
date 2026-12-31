# CYD hardware

Verify PCB and display markings, flash size and wiring before installation. Dual USB alone does not identify the controller. The default assumes classic ESP32, 4 MiB flash, no PSRAM and 240 × 320 portrait. Select ESP32-2432S028-7789 for ST7789V or ESP32-2432S028 for ILI9341. Use rotation "0" or "180" for portrait, "90" or "270" for landscape. The two 0x1F0000 OTA slots leave 64 KiB for NVS. Changing layout requires a reviewed wired install.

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

The calibration screen opens automatically on the first boot of a new firmware image. Tap the center of each of the four green targets and lift your finger after each tap. Invalid taps restart the sequence. The first-boot screen waits for you to finish. After a successful calibration, the CYD opens Hardware check and restores the saved mapping on subsequent restarts. To check it, touch near the bottom left and bottom right in the hardware screen. The displayed coordinates should be near (0, 239) and (319, 239).

To repeat it manually, use **Setup → Display & quiet hours → Calibrate touch** or press **Calibrate touch** on the CYD's ESPHome device page in Home Assistant. A manual attempt times out after 45 seconds of inactivity and restores the previous mapping. Reinstalling a byte-identical firmware image with preferences intact keeps the calibration. An erased preference area or a new firmware image opens calibration again.

The up and down arrows scroll within the current list. Chat history still uses **Newer** and **Older** to load separate pages from storage.
