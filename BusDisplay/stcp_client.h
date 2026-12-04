#ifndef STCP_CLIENT_H
#define STCP_CLIENT_H

#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <cstddef>
#include <cstdint>

#include "stcp_parser.h"

// Persistent HTTPS client for STCP realtime stop endpoints.
// Reuses the underlying TLS/HTTP connection across back-to-back requests
// (keep-alive), streams JSON directly from the socket when Content-Length is
// known, and falls back to a fixed-size buffer for chunked responses.
class StcpClient {
 public:
  void begin();
  void resetConnection();

  // Fetches and parses realtime arrivals for `stopCode` into `out`.
  // Returns true on HTTP 200 and valid JSON; on failure `out` is untouched.
  bool fetchStop(const char* stopCode, StopSchedule& out);

 private:
  static constexpr size_t CHUNKED_RX_BUFFER_SIZE = 16384;
  // Apache 2.4 closes idle keep-alive sockets after ~5s; recycle before that.
  static constexpr uint32_t KEEP_ALIVE_IDLE_MAX_MS = 4000;

  WiFiClientSecure client_;
  HTTPClient http_;
  char rxBuf_[CHUNKED_RX_BUFFER_SIZE] = {};
  bool hasActiveConn_ = false;
  uint32_t lastActivityMs_ = 0;
};

#endif  // STCP_CLIENT_H
