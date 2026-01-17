# Bus Display - M5Stack PaperS3

Real-time bus timetable display using M5Stack PaperS3 e-ink device.

## Hardware
- **Device:** M5Stack PaperS3 (ESP32-S3R8)
- **Display:** 4.7" E-ink (960x540)
- **Connectivity:** WiFi 2.4GHz

## Quick Start

### 1. Install Arduino CLI
```bash
brew install arduino-cli
arduino-cli config init
```

### 2. Install M5Stack Core
```bash
arduino-cli config add board_manager.additional_urls \
  https://m5stack.oss-cn-shenzhen.aliyuncs.com/resource/arduino/package_m5stack_index.json

arduino-cli core update-index
arduino-cli core install m5stack:esp32
arduino-cli lib install M5GFX M5Unified
```

### 3. Configure WiFi
```bash
cp credentials.h.example credentials.h
nano credentials.h  # Add your WiFi SSID and password
```

### 4. Upload
```bash
arduino-cli compile --fqbn m5stack:esp32:m5stack_papers3 .
arduino-cli upload --fqbn m5stack:esp32:m5stack_papers3 --port /dev/tty.usbmodem1101 .
```

Press the power button on the device to boot.

## Project Status
- ✅ Hardware setup complete
- ✅ E-ink display working
- ✅ WiFi connectivity established
- 🚧 Bus API integration (in progress)

## Documentation
See [PROJECT_NOTES.md](PROJECT_NOTES.md) for complete documentation including:
- Hardware pin mappings
- TinyGo attempt (documented for reference)
- WiFi troubleshooting
- Development journey

## Important Notes
- **WiFi:** ESP32 only supports 2.4GHz networks
- **Credentials:** Never commit `credentials.h` - it's in .gitignore
- **Boot:** Press power button after flashing to start the device
- **Port:** Usually `/dev/tty.usbmodem1101` on macOS

## License
MIT
