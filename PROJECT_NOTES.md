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
| USB Detection | Digital | GPIO5 | USB power detect (>0.2V) |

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

---

## Current Working Code

**Location:** `/Users/ctw01569/Repositories/github/bus-display/BusDisplay.ino`

```cpp
#include <M5Unified.h>

void setup() {
  auto cfg = M5.config();
  M5.begin(cfg);

  M5.Display.fillScreen(TFT_WHITE);
  M5.Display.setTextColor(TFT_BLACK);
  M5.Display.setTextSize(3);
  M5.Display.setCursor(50, 50);
  M5.Display.println("Bus Display");
  
  M5.Display.setTextSize(2);
  M5.Display.setCursor(50, 120);
  M5.Display.println("M5Stack PaperS3");
  M5.Display.setCursor(50, 150);
  M5.Display.println("Hello from Arduino!");

  M5.Display.drawRect(40, 40, 400, 200, TFT_BLACK);
  M5.Display.display();
}

void loop() {
  M5.update();
  delay(1000);
}
```

---

## WiFi Configuration ✅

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

### Display Output on Success
When WiFi connects successfully, the screen shows:
- ✅ "WiFi Connected!"
- SSID: Your network name
- IP: Local IP address (e.g., 192.168.1.100)
- Signal: Strength in dBm (e.g., -45 dBm = excellent)
- Channel: WiFi channel number

### Current Status
- ✅ WiFi setup complete
- ✅ Successfully connected to "NOS_6D36"
- ✅ Credentials securely stored in gitignored file
- ✅ Serial debugging available
- ✅ Connection monitoring every 10 seconds

---

## Current Status ✅

**All core features implemented and working!**

### Working Features
- ✅ WiFi connectivity (2.4GHz)
- ✅ STCP API integration
- ✅ Multi-stop monitoring (4 stops)
- ✅ Auto-cycling display (15s per stop)
- ✅ Real-time data refresh (30s)
- ✅ JSON parsing with ArduinoJson
- ✅ Clean e-ink display layout
- ✅ Status indicators (On time/Delayed)
- ✅ WiFi signal monitoring
- ✅ Last update timestamp

### Current Configuration
- **Stops Monitored:**
  1. STLZ1 - Sta. Luzia
  2. PPR2 - Pça. da República
  3. AAL2 - Alameda
  4. TRD1 - Trindade

- **Display Cycle:** 15 seconds per stop
- **Data Refresh:** 30 seconds
- **Network:** NOS_6D36 (2.4GHz) ✅

### Touchscreen Controls
The display supports three-zone touch navigation:

- **Left Third:** Previous stop (with partial refresh)
- **Middle Third:** Force full refresh + fetch new data from API (clears ghosting)
- **Right Third:** Next stop (with partial refresh)

Touch resets auto-cycle timer for manual browsing.

### Display Refresh Technology
The project uses intelligent e-ink refresh modes:

**Partial Refresh (`epd_text` mode):**
- Used for normal stop cycling and navigation
- Fast refresh speed (~1-2 seconds)
- Optimized for text clarity and power efficiency
- May accumulate slight ghosting over time

**Full Refresh (`epd_quality` mode):**
- Triggered every 5 minutes automatically
- Triggered manually by tapping middle of screen
- High quality refresh that clears all ghosting
- Slower refresh speed (~3-4 seconds) with full black/white flash
- Ensures long-term display clarity

### Font Support
- **Font Family:** lgfxJapanGothic (UTF-8/Unicode support)
- **Portuguese Characters:** Full support for accented characters (á, é, í, ó, ú, ã, õ, ç)
- **Font Sizes:**
  - 40pt: Headers, route numbers, arrival times
  - 32pt: Stop names
  - 24pt: Destinations
  - 16pt: Status and footer text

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

### Implementation
The sketch fetches data for the current stop, parses the JSON, and displays up to 5 upcoming buses. It cycles through all configured stops automatically.

```cpp
// Configurable stops
const char* STOPS[] = {"STLZ1", "PPR2", "AAL2", "TRD1"};
const int NUM_STOPS = 4;

// Timing
const unsigned long UPDATE_INTERVAL = 30000;   // 30s data refresh
const unsigned long CYCLE_INTERVAL = 15000;    // 15s per stop
```

---

## Display Layout

### Screen Sections
```
┌─────────────────────────────────────────────┐
│  STCP Bus Times                  Stop 1/4   │ ← Header
│  Sta. Luzia (STLZ1)                         │
├─────────────────────────────────────────────┤
│  300  Aliados - H.S.João           5 min    │ ← Bus 1
│  On time                                     │
├─────────────────────────────────────────────┤
│  300  Aliados - H.S.João          12 min    │ ← Bus 2
│  Delayed                                     │
├─────────────────────────────────────────────┤
│  ...                                         │
├─────────────────────────────────────────────┤
│  Updated: 18:24    WiFi: -45 dBm            │ ← Footer
└─────────────────────────────────────────────┘
```

### Font Sizes
- **Header:** Size 3 (title), Size 2 (stop name)
- **Route Number:** Size 3 (bold)
- **Destination:** Size 2
- **Arrival Time:** Size 4 (emphasis)
- **Status/Footer:** Size 1

### Colors
- Background: White
- Text: Black
- Separator lines: Black/Light Grey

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

---

## Notes for Next Session

1. **WiFi credentials needed:** SSID and password for testing
2. **Bus API details:** Which service/city? API key required?
3. **Design preferences:** Minimalist vs detailed? Colors (black/white/gray)?
4. **Update frequency:** How often to refresh? (e.g., every 60s, 5 min?)
5. **Power source:** Battery vs USB? Need power optimization?

---

**Session Status:** 🎉 **Project Complete!** All core features implemented and working  
**Current Features:** WiFi connected, STCP API integrated, 4 stops cycling, real-time updates  
**Current Network:** NOS_6D36 (2.4GHz) ✅  
**Stops Monitored:** STLZ1, PPR2, AAL2, TRD1 ✅
