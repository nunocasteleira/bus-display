# Bus Display - M5Stack PaperS3

Real-time bus timetable display for STCP (Porto, Portugal) using M5Stack PaperS3 e-ink device.

## Hardware
- **Device:** M5Stack PaperS3 (ESP32-S3R8)
- **Display:** 4.7" E-ink (960x540)
- **Connectivity:** WiFi 2.4GHz

## Features
- ✅ Real-time STCP bus arrival times (verified TLS via ESP-IDF `x509_crt_bundle`)
- ✅ Split-screen paired stop monitoring (2 stops per page, 2 pages)
- ✅ Declarative C++ component UI rendered onto an offscreen PSRAM `M5Canvas` with dirty-checking
- ✅ **Grouped by Line (`Por linha`, default)** & **Chronological (`Ordem`)** views — toggle instantly from cache
- ✅ Dynamic collision-free monochrome route badges (5 high-contrast e-ink styles consistent across columns)
- ✅ Top status rail with live indicator, `STCP · HH:MM`, page dots, view-mode switch, battery `%`/charging, and WiFi bars
- ✅ Background Core-0 FreeRTOS HTTPS fetch worker (`10 KB` stack) so Core-1 touch polling stays 100% responsive (`~20 ms` ticks) even during slow or timing-out API calls
- ✅ Auto-cycling pages (30s per page) & 60s per-stop cache refresh at 80 MHz CPU with WiFi modem sleep
- ✅ Automatic USB vs. battery power management (`GPIO5` ADC detection): continuous live mode on USB, ESP32-S3 Light Sleep + `GPIO48` touch wake on battery, overnight `01:00–06:00` BM8563 RTC power-off, and `3.40 V` low-battery cutoff
- ✅ Fast partial refreshes (`epd_fastest`, ~0.85–0.97s) with periodic full refreshes (`epd_quality` every 15 min / 20 partials)
- ✅ Direct GT911 touchscreen poller (top-rail mode toggle + left/middle/right body zones + 3s middle long-press for Maintenance Mode)
- ✅ **Runtime Configuration & Web OTA (no USB needed):** Layered `NVS (Preferences)` → optional microSD `/config.json` boot import → compile-time defaults, plus on-demand Maintenance Mode (`WebServer` + `Update.h` `.bin` upload, QR code on e-ink, and automatic SoftAP fallback if WiFi fails at boot)
- ✅ Portuguese language interface with UTF-8 support

## Quick Start

### 1. Install Arduino CLI
```bash
brew install arduino-cli
arduino-cli config init
```

### 2. Install M5Stack Core & Libraries
```bash
# Add board URLs
arduino-cli config add board_manager.additional_urls \
  https://m5stack.oss-cn-shenzhen.aliyuncs.com/resource/arduino/package_m5stack_index.json

# Install ESP32 core and libraries
arduino-cli core update-index
arduino-cli core install m5stack:esp32
arduino-cli lib install M5GFX M5Unified ArduinoJson
```

### 3. Configure WiFi
```bash
cd BusDisplay
cp credentials.h.example credentials.h
nano credentials.h  # Add your WiFi SSID and password (2.4GHz network)
```

### 4. Configure Bus Stops (Optional)
Edit `BusDisplay/config.h` to change monitored stop pairs (left and right columns):
```cpp
constexpr StopPair STOP_PAIRS[] = {
  {"PPR2", "PPR1"},
  {"STLZ1", "STLZ2"}
};
```
(`NUM_PAGES` is derived automatically from `STOP_PAIRS`.)

Find stop codes at: https://www.stcp.pt/

### 5. Compile & Upload
```bash
cd BusDisplay
arduino-cli compile --fqbn m5stack:esp32:m5stack_papers3 .
arduino-cli upload --fqbn m5stack:esp32:m5stack_papers3 --port /dev/tty.usbmodem1101 .
```

**Press the power button** on the device to boot after flashing.

## Project Structure
```
bus-display/
├── BusDisplay/                     # Arduino sketch (folder name must match .ino)
│   ├── BusDisplay.ino             # Main orchestrator (WiFi, GT911 touch, timers)
│   ├── config.h                   # Stop pairs, API base URL, intervals
│   ├── stop_cache.h               # Per-stop freshness cache helpers
│   ├── stcp_client.{h,cpp}        # Persistent keep-alive HTTPS/streaming client (x509_crt_bundle)
│   ├── stcp_parser.{h,cpp}        # Null-safe filtered JSON parser
│   ├── theme.h                    # 16-level grayscale palette, spacing, layout tokens
│   ├── ui_layout.h                # Pure Rect/layout, route grouping, badge map, dirty-check digest
│   ├── ui_components.{h,cpp}      # Stateless declarative components (TopRail, StopHeader, RouteBadge, Rows)
│   ├── display_ui.{h,cpp}         # Offscreen PSRAM M5Canvas renderer & EPD refresh scheduler
│   ├── text_utils.{h,cpp}         # UTF-8 truncation & Porto DST time formatting
│   ├── runtime_utils.h            # RSSI bars, retry backoff, wrap-safe timers
│   ├── fetch_coordinator.h        # Core-0/Core-1 fetch request coalescing, cancellation, and sleep parking state machine
│   ├── power_policy.h             # USB/battery classification, quiet hours, sleep scheduling, low-battery debounce
│   ├── touch_gesture.h            # Pure press/hold gesture tracker (instant taps + 3s middle long-press)
│   ├── runtime_config.{h,cpp}     # Runtime config model, validation, JSON serialization & secret redaction
│   ├── config_store.{h,cpp}       # NVS (Preferences) persistence + optional microSD /config.json boot import
│   ├── maintenance_portal.{h,cpp} # On-demand Web UI (stops/timing/WiFi) + streaming .bin OTA + SoftAP captive portal
│   ├── credentials.h              # Your WiFi credentials (gitignored)
│   └── credentials.h.example      # Credentials template
├── tests/                         # Host-side C++17 unit tests (run in CI)
├── README.md                      # This file
└── PROJECT_NOTES.md              # Hardware & development notes
```

**Note:** Arduino requires the sketch file (`BusDisplay.ino`) to be in a folder with the exact same name (`BusDisplay/`). This is Arduino's standard convention.

## Display Information

### Current Stop Pairs Monitored
Each page shows two stops side by side (left and right columns):
1. **Page 1:** `PPR2` & `PPR1` — Parque da Prelada
2. **Page 2:** `STLZ1` & `STLZ2` — Sta. Luzia

The display automatically cycles through pages every 30 seconds, showing up to 5 grouped routes (with staggered follow-up times) or 6 chronological arrivals per stop.

### Touchscreen Controls
- **Tap Top Rail Switch (`Por linha` / `Ordem`)** → Toggle Grouped ↔ Chronological view instantly from cache (no network fetch)
- **Tap Left Third (body)** → Previous page (instant from cache + `epd_fastest`)
- **Short Tap Middle Third (body)** → Force full refresh + fetch new data (`epd_quality`, clears ghosting)
- **Long-Press Middle Third (3 seconds)** → Enter **Maintenance Mode** (Web UI + OTA firmware upload + QR code)
- **Tap Right Third (body)** → Next page (instant from cache + `epd_fastest`)

Touch resets the auto-cycle timer, allowing manual browsing without auto-switching for the configured cycle interval.

### Refresh Modes
- **Dirty-Checking:** Skips e-ink updates completely when the rendered page state hash hasn't changed.
- **Fastest Partial Refresh (`epd_fastest`):** Updates only changed pixels with zero full-screen flash (~0.85–0.97 s total on PaperS3) for page cycling, arrival updates, and view toggles.
- **Full Refresh (`epd_quality`):** 16-level grayscale refresh (~2.7 s) on boot, every 20 partial refreshes / 15 minutes, or on middle-tap to clear accumulated ghosting.

### Power Management (USB vs. Battery)
- **80 MHz CPU + WiFi Modem Sleep:** Runs at 80 MHz with `WIFI_PS_MIN_MODEM` in both USB and battery modes.
- **USB Detection (`GPIO5` ADC + Charger Status):** Automatically distinguishes external USB power (`GPIO5 >= 150 mV` or charging active) from battery operation—even once the battery reaches 100% and charging stops.
- **Battery Light Sleep + Instant Touch Wake:** On battery, suspends WiFi (`esp_wifi_stop()`) and enters ESP32-S3 Light Sleep between scheduled 30s cycles / 60s refreshes, waking on either timer or screen touch (`GPIO48` active-low). Stays awake 5 seconds after any touch for snappy multi-tap browsing; cached page flips and view toggles render without powering up WiFi.
- **Overnight Quiet Hours (`01:00–06:00`, Europe/Lisbon):** Syncs local time via NTP to the BM8563 RTC. On battery during quiet hours, displays *"Modo noturno"* and calls `M5.Power.timerSleep(06:00)` to cut main power until 06:00. Pressing the side button during quiet hours keeps the display active for a 5-minute grace window (reset on each touch) to check night buses.
- **Low-Battery Cutoff:** On battery, after 3 consecutive readings `<= 3.40 V`, displays *"Bateria fraca — Ligue o carregador USB-C"* and powers off cleanly.

### On-Screen Display
- Top utility rail: live indicator dot, `STCP · HH:MM` (or `Horário` for schedule-only feeds), page dots, `Por linha | Ordem` toggle, battery icon + `%` (with charging bolt), and WiFi signal bars (`WiFi Off` when disconnected)
- Single-line stop headers: bold stop name + monospace stop code above a 4px anchor rule (with `!` stale indicator if a refresh fails)
- Dynamic collision-free monochrome route badges (5 styles consistent across both columns)
- Destination/headsign (UTF-8 truncated to fit) + muted `+Xm atraso` when delayed `>= 3` minutes
- Right-aligned arrival time (`Agora` or minutes) with follow-up times (`19m · 44m`) in Grouped view

## Configuration

### Runtime Configuration & OTA Updates (Recommended — No USB Needed)
The firmware uses a layered configuration chain:
1. **NVS (`Preferences`)** — saved from the on-demand Web UI (persists across reboots and OTA updates).
2. **microSD `/config.json` (optional)** — checked once at boot (SPI `CS=47, SCK=39, MOSI=38, MISO=40`) and automatically imported into NVS whenever its content hash changes, then unmounted immediately so the SD slot draws no power.
3. **Compile-time defaults** — `BusDisplay/config.h` and `BusDisplay/credentials.h`.

**Entering Maintenance Mode (zero battery impact during normal use):**
- **On your Wi-Fi:** Hold the **middle third** of the screen for **3 seconds**. The display parks background fetches, starts a local web server (`http://<ip>/` and `http://busdisplay.local/`), and shows a scannable QR code on the e-ink screen.
- **If Wi-Fi fails at boot:** Automatically opens a temporary SoftAP (`BusDisplay-Setup`) secured with a freshly generated 8-digit PIN + Wi-Fi QR code on screen (`http://192.168.4.1/` with captive portal).
- **Exiting:** Tap the screen, click *Sair da manutenção*, or wait 5 minutes of inactivity to return automatically to normal low-power display mode.

**Over-the-Air (OTA) Firmware Updates:**
1. Export a compiled `.bin` (PaperS3's default `app3M_fat9M_16MB` partition table includes dual 3 MB `app0`/`app1` OTA slots):
   ```bash
   arduino-cli compile --fqbn m5stack:esp32:m5stack_papers3 --export-binaries BusDisplay
   ```
2. Open Maintenance Mode, select `BusDisplay/build/m5stack.esp32.m5stack_papers3/BusDisplay.ino.bin`, and click **Enviar & Atualizar Firmware** (~23 s over Wi-Fi, automatic reboot with no USB cable or power-button press).

**Optional microSD `/config.json` Example:**
```json
{
  "stop_pairs": [["PPR2", "PPR1"], ["STLZ1", "STLZ2"]],
  "update_interval_s": 60,
  "cycle_interval_s": 30,
  "quiet_hours_start": "01:00",
  "quiet_hours_end": "06:00",
  "wifi_ssid": "Your24GHzWiFi",
  "wifi_password": "YourPassword"
}
```
All fields are optional (partial files overlay only the fields provided).

### Changing Compile-Time Defaults
Edit `STOP_PAIRS[]` and intervals in `BusDisplay/config.h` (`NUM_PAGES` updates automatically):
```cpp
constexpr StopPair STOP_PAIRS[] = {
  {"YOUR_LEFT_1", "YOUR_RIGHT_1"},
  {"YOUR_LEFT_2", "YOUR_RIGHT_2"}
};
```

## Project Status
- ✅ Hardware setup complete
- ✅ E-ink display working
- ✅ WiFi connectivity established
- ✅ STCP API integration complete
- ✅ Multi-stop cycling implemented
- ✅ Real-time bus data displaying
- 🎉 **Project Complete!**

## Documentation
See [PROJECT_NOTES.md](PROJECT_NOTES.md) for:
- Complete hardware pin mappings
- Development journey (TinyGo attempt)
- WiFi troubleshooting guide
- API integration details
- Session history

## API Reference
- **STCP API:** `https://stcp.pt/api/stops/{STOP_ID}/realtime`
- **Format:** JSON
- **Authentication:** None required
- **Rate limit:** Unknown (using 30s intervals to be respectful)

## Important Notes
- **WiFi:** ESP32 only supports **2.4GHz** networks (not 5GHz)
- **Credentials:** Never commit `credentials.h` - it's gitignored
- **Boot:** Press power button after flashing to start the device
- **Port:** Usually `/dev/tty.usbmodem1101` on macOS
- **Arduino Folder:** The sketch must be in `BusDisplay/BusDisplay.ino` (Arduino requirement)

## Troubleshooting

### No buses showing
- Check stop codes are correct
- Verify WiFi is connected (shown at bottom of screen)
- Check serial monitor: `arduino-cli monitor -p /dev/tty.usbmodem1101 -c baudrate=115200`

### WiFi won't connect
- Ensure network is 2.4GHz (not 5GHz)
- Check credentials in `BusDisplay/credentials.h`
- Move device closer to router

### Display not updating
- Press power button to reboot
- Check serial monitor for errors
- Verify STCP API is accessible: `curl https://stcp.pt/api/stops/STLZ1/realtime`

## Contributing
Feel free to fork and customize for your local transit system!

## License
MIT
