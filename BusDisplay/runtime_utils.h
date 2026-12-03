#ifndef RUNTIME_UTILS_H
#define RUNTIME_UTILS_H

#include <cstdint>

// Converts WiFi connection state and RSSI (dBm) into 0..4 signal bars.
// Returns 0 when disconnected or when RSSI is non-negative (ESP32 reports 0
// while disconnected or associating).
inline int rssiToWifiBars(bool connected, int rssi) {
  if (!connected || rssi >= 0) {
    return 0;
  }
  if (rssi > -55) return 4;
  if (rssi > -65) return 3;
  if (rssi > -75) return 2;
  if (rssi > -85) return 1;
  return 0;
}

// Wrap-around-safe elapsed check for 32-bit millisecond counters (millis()).
inline bool isIntervalElapsed(uint32_t nowMs, uint32_t lastMs, uint32_t intervalMs) {
  return static_cast<uint32_t>(nowMs - lastMs) >= intervalMs;
}

// Computes the next fetch interval with exponential backoff on repeated
// failures (0 or 1 failure -> base, 2 -> 2x, 3 -> 4x, ...), capped at
// maxIntervalMs.
inline uint32_t computeRetryIntervalMs(
  uint32_t baseIntervalMs,
  unsigned int consecutiveFailures,
  uint32_t maxIntervalMs
) {
  if (baseIntervalMs >= maxIntervalMs || consecutiveFailures <= 1) {
    return baseIntervalMs < maxIntervalMs ? baseIntervalMs : maxIntervalMs;
  }

  uint32_t interval = baseIntervalMs;
  unsigned int shifts = consecutiveFailures - 1;
  for (unsigned int i = 0; i < shifts; ++i) {
    if (interval >= maxIntervalMs / 2) {
      return maxIntervalMs;
    }
    interval *= 2;
  }
  return interval;
}

inline int nextPageIndex(int current, int numPages) {
  if (numPages <= 0) return 0;
  return (current + 1) % numPages;
}

inline int prevPageIndex(int current, int numPages) {
  if (numPages <= 0) return 0;
  return (current - 1 + numPages) % numPages;
}

#endif  // RUNTIME_UTILS_H
