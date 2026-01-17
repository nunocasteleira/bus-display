# Bus Display - M5Stack PaperS3

Real-time bus timetable display for STCP (Porto, Portugal) using M5Stack PaperS3 e-ink device.

## Hardware
- **Device:** M5Stack PaperS3 (ESP32-S3R8)
- **Display:** 4.7" E-ink (960x540)
- **Connectivity:** WiFi 2.4GHz

## Features
- ✅ Real-time STCP bus arrival times
- ✅ Multiple stop monitoring (4 stops)
- ✅ Auto-cycling display (15s per stop)
- ✅ Auto-refresh every 30 seconds
- ✅ Shows route, destination, arrival time, status
- ✅ WiFi signal and last update timestamp
- ✅ Touchscreen navigation (left/middle/right zones)
- ✅ Fast partial refresh for quick updates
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
Edit `BusDisplay/BusDisplay.ino` to change monitored stops:
```cpp
// Change these stop codes to your preferred stops
const char* STOPS[] = {"STLZ1", "PPR2", "AAL2", "TRD1"};
```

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
│   ├── BusDisplay.ino             # Main sketch
│   ├── credentials.h              # Your WiFi credentials (gitignored)
│   └── credentials.h.example      # Credentials template
├── README.md                      # This file
└── PROJECT_NOTES.md              # Detailed documentation
```

**Note:** Arduino requires the sketch file (`BusDisplay.ino`) to be in a folder with the exact same name (`BusDisplay/`). This is Arduino's standard convention.

## Display Information

### Current Stops Monitored
1. **STLZ1** - Sta. Luzia
2. **PPR2** - Pça. da República
3. **AAL2** - Alameda
4. **TRD1** - Trindade

The display automatically cycles through each stop every 15 seconds, showing up to 5 upcoming bus arrivals per stop.

### Touchscreen Controls
The display is divided into three touch zones:

- **Tap Left Third** → Previous stop (partial refresh)
- **Tap Middle Third** → Force full refresh + fetch new data (clears ghosting)
- **Tap Right Third** → Next stop (partial refresh)

Touch resets the auto-cycle timer, allowing manual browsing without auto-switching for 15 seconds.

### Refresh Modes
- **Partial Refresh (epd_text):** Fast updates for stop cycling - optimized for text clarity
- **Full Refresh (epd_quality):** High quality refresh every 5 minutes or when middle-tapping - clears accumulated ghosting

### On-Screen Display
- Stop name and code (e.g., "Sta. Luzia (STLZ1)")
- Stop indicator (e.g., "Stop 1/4")
- Bus route number (large, bold)
- Destination/headsign
- Arrival time in minutes
- Status (On time / Delayed)
- Last update time
- WiFi signal strength

## Configuration

### Changing Bus Stops
Edit the `STOPS[]` array in `BusDisplay/BusDisplay.ino`:
```cpp
const char* STOPS[] = {"YOUR_STOP_1", "YOUR_STOP_2", "YOUR_STOP_3"};
const int NUM_STOPS = 3;  // Update count
```

### Adjusting Update Intervals
```cpp
const unsigned long UPDATE_INTERVAL = 30000;   // Data refresh (ms)
const unsigned long CYCLE_INTERVAL = 15000;    // Stop rotation (ms)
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
