# Bus Display Project - Session Notes

**Date:** 2026-01-17  
**Hardware:** M5Stack PaperS3 (ESP32-S3R8)  
**Display:** 4.7" E-ink (EPD_ED047TC1, 960x540, parallel interface)

## Project Goal
Build a real-time bus timetable display using Go (attempted) then Arduino, showing bus stop schedules on the e-ink screen with API data.

---

## Hardware Configuration

### M5Stack PaperS3 Specifications
- **MCU:** ESP32-S3 (dual-core, 240MHz, 8MB PSRAM)
- **Display:** EPD_ED047TC1 (4.7", 960x540 pixels)
- **Connectivity:** WiFi, BT 5.0 LE
- **USB:** Serial/JTAG via `/dev/tty.usbmodem1101`

### Pin Mappings

#### E-Paper Display (EPD_ED047TC1)
| Signal | GPIO | Purpose |
|--------|------|---------|
| DB0-7 | 6,14,7,12,9,11,8,10 | 8-bit parallel data bus |
| SPV | 17 | Start pulse vertical |
| CKV | 18 | Clock vertical |
| XSTL (STH) | 13 | Start pulse horizontal |
| XLE (OE) | 15 | Latch enable / Output enable |
| PWR | 45 | Power control |

#### Peripherals
| Device | Interface | Pins | Notes |
|--------|-----------|------|-------|
| GT911 (Touch) | I2C | SDA=41, SCL=42, INT=48 | Capacitive touch |
| BM8563 (RTC) | I2C | SDA=41, SCL=42, INT=48 | Real-time clock |
| BMI270 (IMU) | I2C | SDA=41, SCL=42 | 6-axis motion sensor |
| Battery ADC | Analog | GPIO3 | Battery voltage monitoring |
| Buzzer | PWM | GPIO21 | Audio feedback |
| SD Card | SPI | CS=47, SCK=39, MOSI=38, MISO=40 | Storage |
| USB Detection | Analog (ADC1) | GPIO5 | USB power detect (~310 mV on USB vs <150 mV on battery; use `analogReadMilliVolts(5)`, NOT `digitalRead(5)`) |

#### Grove Port (HC1.25-4P)
| Pin | GPIO | Function |
|-----|------|----------|
| Black | GND | Ground |
| Red | 3V3 | Power |
| Yellow | 1 | Custom I/O |
| White | 2 | Custom I/O |

---

## Development Journey

### Attempt 1: TinyGo (Failed)
**Why we tried:** Go is a great language, TinyGo compiles to microcontrollers.

**Issues encountered:**
1. ✅ TinyGo installed and working
2. ✅ Code compiled successfully
3. ❌ **Boot issue:** Device wouldn't run after flash
4. ✅ **Solution:** Flash mode must be `dio` not `dout`
5. ✅ **Solution:** Must press power button after flashing to boot
6. ❌ **Critical blocker:** TinyGo lacks ESP32-S3 LCD I80 peripheral driver needed for e-ink display

**Flash command that worked:**
```bash
tinygo build -target=esp32s3 -o main.bin main.go
esptool --chip=esp32s3 --port /dev/tty.usbmodem1101 write-flash 0x0000 main.bin -ff 80m -fm dio
```

**Key learning:** E-paper displays need hardware-accelerated parallel bus (LCD I80 peripheral) for proper timing. Bit-banging GPIO is too slow.

### Attempt 2: Arduino/C++ (Success! ✅)

**Setup steps:**
```bash
# Install Arduino CLI
brew install arduino-cli

# Configure board URLs
arduino-cli config add board_manager.additional_urls \
  https://m5stack.oss-cn-shenzhen.aliyuncs.com/resource/arduino/package_m5stack_index.json \
  https://espressif.github.io/arduino-esp32/package_esp32_index.json

# Install cores and libraries
arduino-cli core update-index
arduino-cli core install m5stack:esp32
arduino-cli lib install M5GFX M5Unified

# Compile & upload
cd arduino/BusDisplay
arduino-cli compile --fqbn m5stack:esp32:m5stack_papers3 .
arduino-cli upload --fqbn m5stack:esp32:m5stack_papers3 --port /dev/tty.usbmodem1101 .
```

**First successful sketch:** Simple "Hello from Arduino!" text displayed on e-ink screen.

---

## Important Discoveries

### 1. M5Stack PaperS3 Boot Behavior
- After flashing, device does NOT auto-boot
- **Must press power button** to start the program
- Double-press power = turn off (when USB connected)
- Single-press = turn on

### 2. Flash Mode Requirements
- ESP32-S3 on PaperS3 requires `dio` flash mode
- Using `dout` causes boot failures
- This applies to both TinyGo and Arduino uploads

### 3. Display Driver Architecture
The e-ink display uses:
- **Hardware:** ESP32-S3's LCD I80 parallel interface
- **Libraries:** M5GFX (graphics) + EPDiy-derived driver
- **Power sequence:** OE high → PWR high → SPV high (with delays)
- **Waveforms:** Complex LUT tables for black/white/gray transitions

### 4. E-ink Display Characteristics
- **Refresh time:** ~2-3 seconds for full screen
- **Ghosting:** Partial updates can cause ghosting, full refresh clears it
- **Power:** Low power when static, higher during refresh
- **Lifespan:** Limited refresh cycles (~millions)

### 5. PaperS3 Power & USB-CDC Hardware Findings (Verified on Device)
- **USB-CDC Backpressure (`HWCDC`):** With `CDCOnBoot=cdc`, plugging into a host without an active serial monitor causes `HWCDC::write()` to block ~2.0 s per `Serial.printf()` once the host buffer fills. Always call `Serial.setTxTimeoutMs(0)` under `#if ARDUINO_USB_CDC_ON_BOOT`.
- **`GPIO5` (`USB_DET`) is Analog, Not Digital:** On USB power, `GPIO5` measures `~310 mV` via `analogReadMilliVolts(5)` (below ESP32-S3's digital `VIH`), so `digitalRead(5)` reads `0`. Use `analogReadMilliVolts(5) >= 150 || M5.Power.isCharging()` to detect external USB power even after charging finishes at 100%.
- **Light Sleep + `GPIO48` Touch Wake:** `GPIO48` is outside the RTC IO range (GPIO0–21), so touch wakes from Light Sleep via `gpio_wakeup_enable(GPIO_NUM_48, GPIO_INTR_LOW_LEVEL)` + `esp_sleep_enable_gpio_wakeup()`, but cannot wake from Deep Sleep. Stopping WiFi (`esp_wifi_stop()`) before `esp_light_sleep_start()` avoids modem wake overhead and resumes cleanly in ~1.2 s (`esp_wifi_start()` + `esp_wifi_connect()`).
- **USB Re-enumeration After Light Sleep:** Plugging USB-C into a host while the ESP32-S3 is in Light Sleep causes the host to miss the initial USB handshake. Pulsing `USB_SERIAL_JTAG.conf0` (`dp_pullup` / `usb_pad_enable`) on `Battery → USB` transition forces clean host re-enumeration without rebooting.
- **Overnight BM8563 Alarm (`M5.Power.timerSleep(rtc_time_t)`):** Stores local Europe/Lisbon time in the BM8563 via NTP (`WET0WEST,M3.5.0/1,M10.5.0`) and pulses `GPIO44` to cut the main battery rail until 06:00. Only invoke on battery (cannot cut USB 5V rail).

---

## WiFi Configuration

### Setup Structure
WiFi credentials are stored separately from code to keep them secure and out of version control.

**File Structure:**
```
bus-display/
├── BusDisplay/                      # Arduino sketch folder
│   ├── BusDisplay.ino              # Main sketch (name must match folder)
│   ├── credentials.h                # YOUR credentials (gitignored)
│   └── credentials.h.example        # Template for others
├── README.md                       # Quick start guide
└── PROJECT_NOTES.md               # Detailed documentation
```

**Why the folder structure?** Arduino requires the sketch file (`.ino`) to be in a folder with the exact same name. This is Arduino's standard convention and cannot be flattened.

### How to Configure WiFi Credentials

**Method 1: Create from template**
```bash
cd BusDisplay
cp credentials.h.example credentials.h
nano credentials.h  # Edit with your WiFi details
```

**Method 2: Create directly**
```bash
cd BusDisplay
cat > credentials.h << 'EOF'
// WiFi credentials - This file is in .gitignore
#define WIFI_SSID "YourNetworkName"
#define WIFI_PASSWORD "YourPassword"
EOF
```

**Method 3: Edit existing file**
```bash
nano BusDisplay/credentials.h
# or
open -a TextEdit BusDisplay/credentials.h
```

### File Format
```cpp
// WiFi credentials - This file is in .gitignore
#define WIFI_SSID "YourNetworkName"
#define WIFI_PASSWORD "YourPassword"
```

### How It's Used in Code
```cpp
#include "credentials.h"

void setup() {
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  // ...
}
```

### Important Notes

1. **Git Protection**
   - `credentials.h` is in `.gitignore` and won't be committed
   - `credentials.h.example` is tracked as a template
   - Never commit real credentials!

2. **WiFi Requirements**
   - **2.4GHz only** - ESP32 doesn't support 5GHz WiFi
   - Check your router broadcasts on 2.4GHz band
   - Common naming: "NetworkName" (2.4GHz) vs "NetworkName-5G" (5GHz)

3. **Troubleshooting WiFi**
   - **Status 1 (WL_NO_SSID_AVAIL)**: Network not found
     - Verify SSID is exactly correct (case-sensitive!)
     - Ensure router broadcasts on 2.4GHz
     - Move device closer to router
   - **Status 4 (WL_CONNECT_FAILED)**: Wrong password
     - Double-check password in credentials.h
   - **Status 6 (WL_DISCONNECTED)**: Connection lost
     - Check signal strength (should be > -80 dBm)
     - Verify router stability

4. **Serial Debugging**
   Monitor WiFi connection status:
   ```bash
   arduino-cli monitor -p /dev/tty.usbmodem1101 -c baudrate=115200
   ```
   
   Shows:
   - SSID being connected to
   - Connection attempts (dots)
   - IP address on success
   - Error status codes on failure

5. **Updating Credentials**
   After editing `BusDisplay/credentials.h`:
   ```bash
   cd BusDisplay
   arduino-cli compile --fqbn m5stack:esp32:m5stack_papers3 .
   arduino-cli upload --fqbn m5stack:esp32:m5stack_papers3 --port /dev/tty.usbmodem1101 .
   ```
   Then press the power button to reboot.

---

## Display Refresh & Fonts

### Display Refresh Technology
Benchmarked on the physical PaperS3 ED047TC1 panel at 80 MHz (`960×540` PSRAM `M5Canvas` → `Panel_EPD`):
- **`epd_fastest`** (routine partial refresh): ~969 ms page switch / ~847 ms small tick (`418–539 ms` panel scan). Zero full-screen flash, minimal ghosting, crisp B&W Bayer dithering.
- **`epd_fast`**: ~1145 ms page switch / ~981 ms small tick (`553–716 ms` panel scan).
- **`epd_text`**: ~2739 ms page switch / ~2240 ms small tick (runs erase pass + 12-frame grayscale LUT; nearly as slow as `epd_quality`).
- **`epd_quality`** (full refresh): ~2716 ms (`2312 ms` panel scan). Triggered on boot, every 20 partials / 15 minutes, or middle-third tap to clear ghosting.

### Concurrency & Sleep Findings (Verified on Device)
- **Core-0 FreeRTOS Fetch Worker (`stcp_fetch`):** Runs HTTPS/TLS + Wi-Fi resume on Core 0 (`10,240 B` stack; measured peak `4,276 B`, `5,964 B` headroom; `110.9 KB` min free internal heap during TLS handshake, `6.56 MB` free PSRAM) while Core 1 polls GT911 touch continuously (`maxTick = 21 ms` during active HTTPS).
- **Keep-Alive Reuse:** Fresh TLS fetch ~972 ms → reused keep-alive ~96–174 ms (5.6–10× faster).
- **EPD Wait Before Light Sleep:** Always call `M5.Display.waitDisplay()` before `esp_light_sleep_start()` so M5GFX's async Core-0 `"epd"` task completes its scan (`418–2312 ms`) and turns off the EPD high-voltage rail (`bus->powerControl(false)`).
- **Runtime Config & On-Demand OTA (Verified on Device):** Default PaperS3 partition table (`app3M_fat9M_16MB`) provides dual 3 MB OTA slots (`app0`/`app1`) + 20 KB NVS (`Preferences`). Live Wi-Fi OTA uploaded `2,429,248 B` (77% of 3 MB slot) in `22.8 s`, automatically rebooted from `app0` → `app1`, and preserved 3-page NVS config across OTA (`194.9 KB` free heap at boot, `122.4 KB` free while `WebServer` + mDNS active). Maintenance Mode parks Core 0, temporarily boosts CPU to 160 MHz + `WIFI_PS_NONE`, displays a scannable QR code (`M5GFX::qrcode`), and auto-exits after 5 min of inactivity or tap.

### Font Support
- **Font Family:** `lgfxJapanGothic` (UTF-8/Unicode support)
- **Portuguese Characters:** Supports accented characters (á, é, í, ó, ú, ã, õ, ç)

---

## STCP API Integration

### API Details
- **Base URL:** `https://stcp.pt/api/stops/`
- **Endpoint:** `{STOP_ID}/realtime`
- **Method:** GET
- **Authentication:** None required
- **Format:** JSON

### Example Response
```json
{
  "stop_id": "STLZ1",
  "stop_name": "Sta. Luzia",
  "arrivals": [
    {
      "route_short_name": "300",
      "route_long_name": "",
      "route_color": "#417DBD",
      "route_text_color": "#FFFFFF",
      "trip_headsign": "Aliados - H.S.João",
      "estimated_arrival_time": "2026-01-17T18:29:58+00:00",
      "scheduled_arrival_time": null,
      "delay_minutes": -27,
      "arrival_minutes": 5,
      "status": "ON_TIME",
      "vehicle_id": null,
      "trip_id": "300_0_3|194|D2|T2|N14"
    }
  ],
  "last_updated": "2026-01-17T18:24:36+00:00",
  "data_source": "realtime"
}
```

### Data Extracted
- `stop_name` - Display name
- `arrivals[]` - Array of upcoming buses
  - `route_short_name` - Bus route number
  - `trip_headsign` - Destination
  - `arrival_minutes` - Minutes until arrival
  - `status` - ON_TIME, DELAYED, etc.
  - `route_color` - For future color display

### Libraries Used
- **HTTPClient** - For API requests (built-in)
- **ArduinoJson** - For parsing JSON responses
- **WiFi** - For network connectivity (built-in)

For current stop-pair configuration and split-screen layout details, see `README.md` and `BusDisplay/BusDisplay.ino`.

---

## Next Steps

### Phase 1: WiFi & API Integration
- [x] Connect to WiFi network ✅
- [x] Identify bus API (STCP Porto) ✅
- [x] Make HTTP requests to fetch bus times ✅
- [x] Parse JSON response ✅

### Phase 2: Display Layout Design
- [x] Design UI layout (bus stop name, routes, arrival times) ✅
- [x] Handle multiple bus stops ✅
- [x] Show "live" vs "scheduled" times ✅
- [x] Add refresh indicator ✅

### Phase 3: Power Management (Optional Future Enhancements)
- [ ] Deep sleep between updates
- [ ] Battery monitoring
- [ ] Wake on schedule or button press

### Phase 4: Features (Optional Future Enhancements)
- [ ] Touch interface (GT911)
- [ ] Settings menu
- [ ] Multiple stop favorites
- [ ] Alert for delayed buses
- [ ] Route color display
- [ ] Alternative stop selection

---

## Useful References

### Documentation
- [M5Stack PaperS3 Docs](https://docs.m5stack.com/en/core/papers3)
- [M5GFX GitHub](https://github.com/m5stack/M5GFX)
- [M5Unified GitHub](https://github.com/m5stack/M5Unified)
- [EPDiy Library](https://github.com/vroland/epdiy) (reference for display driver)

### Arduino Libraries
- **M5Unified:** Hardware abstraction (display, touch, sensors, power)
- **M5GFX:** Graphics library with e-ink support
- **WiFi:** ESP32 WiFi (built-in)
- **HTTPClient:** For API requests (built-in)
- **ArduinoJson:** For parsing responses (may need to install)

### Flash Commands
```bash
# Arduino (automatic)
arduino-cli upload --fqbn m5stack:esp32:m5stack_papers3 --port /dev/tty.usbmodem1101 .

# Manual (if needed)
esptool --chip=esp32s3 --port /dev/tty.usbmodem1101 write-flash 0x0 bootloader.bin
```

---

## Troubleshooting

### Device won't boot after flash
- ✅ Press power button once
- ✅ Check flash mode is `dio` not `dout`
- ✅ Verify USB cable is data-capable (not power-only)

### Display not updating
- Screen requires `M5.Display.display()` call to refresh
- E-ink is slow (~2s), be patient
- Check power (GPIO45 should be HIGH)

### Arduino compile errors
- Update core: `arduino-cli core upgrade`
- Reinstall libs: `arduino-cli lib install M5GFX M5Unified --force`
- Check board selection: `m5stack:esp32:m5stack_papers3`

### Port not found
- Replug USB cable
- Check permissions: `ls -l /dev/tty.usbmodem*`
- Try different USB port

---

## Tools & Environment

**macOS Setup:**
- Arduino CLI: `arduino-cli version` → 1.1.2+
- esptool: `esptool version` → 5.1.0
- Board: M5Stack ESP32 core 3.2.5
- Port: `/dev/tty.usbmodem1101`

**Editor:** Any text editor for `.ino` files

**Serial Monitor:**
```bash
arduino-cli monitor -p /dev/tty.usbmodem1101 -c baudrate=115200
```

---

## Learning Resources

### ESP32-S3 Specifics
- Uses Xtensa LX7 dual-core processor
- Has native USB (not UART-to-USB like ESP32)
- PSRAM allows large framebuffers for display

### E-ink Display Technology
- Bistable (retains image without power)
- Requires waveforms for pixel transitions
- Slower than LCD but ultra-low power
- Best for static or infrequently-changing content
