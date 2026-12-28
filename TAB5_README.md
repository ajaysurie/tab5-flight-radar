# M5Stack Tab5 Flight Radar (ESP32-P4 + LVGL 9 + LiveATC)

A hardware-tuned port and enhancement of [`delphicchen/esp32_flight_radar`](https://github.com/delphicchen/esp32_flight_radar) (`lvgl9` branch) for the **M5Stack Tab5 (`K145`)**, using all of its onboard hardware.

## Verified Hardware Specs (`M5TAB5` / `K145`)
- **MCU:** `ESP32-P4NRW32` (Dual-core RISC-V 360 MHz, rev 1.3) + **32 MB HEX PSRAM** (`execute_from_psram: true`, 256 KB L2 cache) + **16 MB Flash**
- **Display:** 5.0" `1280×720` MIPI-DSI (`M5STACK-TAB5-ST7121` / `M5STACK-TAB5-ST7123` with PPA-accelerated LVGL 9 landscape rotation)
- **Touch:** `ST7123` 10-point capacitive multi-touch (`I2C 0x55`, `INT GPIO23`, `RST PI4IOE1 P5`) — backported from upstream ESPHome into `components/st7123/`
- **Wi-Fi 6:** `ESP32-C6` over SDIO slot 1 (`esp32_hosted`, powered by `PI4IOE2 P0`)
- **Audio:** `ES8388` DAC (`I2C 0x10`, `DAC_OUTPUT_BOTH` for internal 1 W speaker + 3.5 mm headphone jack) + `NS4150B` amp (`PI4IOE1 P1`) + 8→16 kHz resampler + 3-channel mixer
- **Battery Monitor:** `INA226` (`I2C 0x41`, `0.005 Ω` shunt) monitoring the removable 2S `7.4V` NP-F550 battery
- **IMU:** `BMI270` (`I2C 0x68`) 6-axis accelerometer/gyroscope
- **Storage & Expansion:** Native 4-bit microSD (`SDMMC slot 0`, LDO ch4 @ 3.3 V) + External Grove Port A I²C (`GPIO53/54`)

## Tab5-Specific Upgrades
1. **LiveATC Streaming Audio:** Dedicated bottom bar (`LIVE ATC`, channel switcher `EWR TWR / EWR APP / EWR DEP / JFK TWR`, `V- / V+`) streaming live `audio/mpeg` directly through the Tab5's speaker and headphone jack.
2. **On-Screen Zoom + 2-Finger Pinch-to-Zoom:** Floating `− | 40mi | +` pill on the radar scope (`10 / 20 / 40 / 75 / 150 / 250 mi`) plus 2-finger pinch/spread gestures.
3. **Overhead & Heavy-Jet Spotter Alert:** Tappable radar banner + 2-tone ATC radar chime (mixed over LiveATC) whenever an airborne aircraft flies within **4 mi** overhead, or a heavy/widebody/military/helicopter flies within **12 mi** (`SPOT ON` toggle).
4. **Full 1280×720 Edge-to-Edge Layout & Live Battery %:** Widened right panel (`538 px`) plus live INA226 battery percentage / charging indicator beside the Wi-Fi icon.
5. **US Aviation Defaults, Full City Names & Auto-Rotate:** Imperial defaults (`ft / kt / mi / °F`), `ADSB.LOL` default feed (no API key required), ~190 offline IATA/ICAO airport city names on selected routes, and BMI270 auto-rotate 180° with 3 s hysteresis.

## Quick Start

```bash
# 1. Create an isolated ESPHome 2026.6.x environment
uv venv --python 3.12 .venv-esphome
uv pip install --python .venv-esphome/bin/python "esphome==2026.6.*"

# 2. First-time USB-C flash with interactive Wi-Fi setup (creates gitignored secrets.yaml)
tools/setup_wifi.sh

# 3. Subsequent wireless OTA updates
ESPHOME_BUILD_PATH=build-radar-m5-tab5 .venv-esphome/bin/esphome run radar-m5-tab5-wifi.yaml --device flight-radar.local
```

> **Panel note:** Units boxed as `ST7123` ship with either an `ST7121` (`FW version: 1`) or `ST7123` (`FW version: 3`) IC. Check the boot log line `ST7123 FW version: X` and set `tab5_panel_model` in `radar-m5-tab5.yaml` accordingly (`M5STACK-TAB5-ST7121` or `M5STACK-TAB5-ST7123`).
