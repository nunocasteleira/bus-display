#!/bin/bash
# Flash script for M5Stack PaperS3
# Usage: ./flash.sh [port]

PORT="${1:-/dev/tty.usbmodem1101}"

tinygo build -target=esp32s3 -o main.bin main.go && \
esptool --chip=esp32s3 --port "$PORT" write-flash 0x0000 main.bin -ff 80m -fm dio

echo ""
echo "✅ Flash complete! Press the power button on PaperS3 to boot."
