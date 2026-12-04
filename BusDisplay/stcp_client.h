#ifndef STCP_CLIENT_H
#define STCP_CLIENT_H

#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <cstddef>

#include "stcp_parser.h"

// Persistent HTTPS client for STCP realtime stop endpoints.
// Reuses the underlying TLS/HTTP connection across requests (keep-alive),
// streams JSON directly from the socket when Content-Length is known, and
// falls back to a fixed-size buffer for chunked responses (no http.getString()).
class StcpClient {
 public:
  void begin();
  void resetConnection();

  // Fetches and parses realtime arrivals for `stopCode` into `out`.
  // Returns true on HTTP 200 and valid JSON; on failure `out` is untouched.
  bool fetchStop(const char* stopCode, StopSchedule& out);

 private:
  static constexpr size_t CHUNKED_RX_BUFFER_SIZE = 16384;

  WiFiClientSecure client_;
  HTTPClient http_;
  char rxBuf_[CHUNKED_RX_BUFFER_SIZE] = {};
};

#endif  // STCP_CLIENT_H
