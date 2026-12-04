# Bus Display - M5Stack PaperS3

Real-time bus timetable display for STCP (Porto, Portugal) using M5Stack PaperS3 e-ink device.

## Hardware
- **Device:** M5Stack PaperS3 (ESP32-S3R8)
- **Display:** 4.7" E-ink (960x540)
- **Connectivity:** WiFi 2.4GHz

## Features
- ✅ Real-time STCP bus arrival times
- ✅ Split-screen paired stop monitoring (2 stops per page, 2 pages)
- ✅ Auto-cycling pages (15s per page)
- ✅ Auto-refresh every 30 seconds
- ✅ Shows route badge, destination, and arrival time (up to 10 arrivals per stop)
- ✅ WiFi signal bars and last update timestamp
- ✅ Touchscreen navigation (left/middle/right zones)
- ✅ Fast partial refresh (`epd_text`) with periodic full refresh (`epd_quality`)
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
│   ├── BusDisplay.ino             # Main orchestrator (WiFi, touch, timers)
│   ├── config.h                   # Stop pairs, API base URL, intervals
│   ├── stop_cache.h               # Per-stop freshness cache helpers
│   ├── stcp_client.{h,cpp}        # Persistent keep-alive HTTPS/streaming client
│   ├── stcp_parser.{h,cpp}        # Null-safe filtered JSON parser
│   ├── display_ui.{h,cpp}         # PaperS3 e-ink layout & rendering
│   ├── text_utils.{h,cpp}         # UTF-8 truncation & Porto DST time formatting
│   ├── runtime_utils.h            # RSSI bars, retry backoff, wrap-safe timers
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

The display automatically cycles through pages every 15 seconds, showing up to 10 upcoming bus arrivals per stop.

### Touchscreen Controls
The display is divided into three touch zones:

- **Tap Left Third** → Previous page (partial refresh)
- **Tap Middle Third** → Force full refresh + fetch new data (clears ghosting)
- **Tap Right Third** → Next page (partial refresh)

Touch resets the auto-cycle timer, allowing manual browsing without auto-switching for 15 seconds.

### Refresh Modes
- **Partial Refresh (`epd_text`):** Fast updates for page cycling — optimized for text clarity
- **Full Refresh (`epd_quality`):** High quality refresh every 5 minutes or when middle-tapping — clears accumulated ghosting

### On-Screen Display
- Page indicator (e.g., `Page 1/2`)
- Left and right stop codes and names
- Bus route number badge (inverted black pill)
- Destination/headsign (truncated to fit column)
- Arrival time (`Agora` or minutes)
- Last update timestamp (`Atualizado: HH:MM`)
- WiFi signal strength bars

## Configuration

### Changing Bus Stops
Edit `STOP_PAIRS[]` in `BusDisplay/config.h` (`NUM_PAGES` updates automatically):
```cpp
constexpr StopPair STOP_PAIRS[] = {
  {"YOUR_LEFT_1", "YOUR_RIGHT_1"},
  {"YOUR_LEFT_2", "YOUR_RIGHT_2"}
};
```

### Adjusting Update Intervals
Edit `BusDisplay/config.h`:
```cpp
constexpr uint32_t UPDATE_INTERVAL_MS = 30000;        // Per-stop cache TTL & refresh
constexpr uint32_t CYCLE_INTERVAL_MS = 15000;         // Page rotation
constexpr uint32_t FULL_REFRESH_INTERVAL_MS = 300000; // Full refresh to clear ghosting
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
