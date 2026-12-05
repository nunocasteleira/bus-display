#include "stcp_client.h"

#include <Arduino.h>
#include <WiFi.h>
#include <cstdio>
#include <cstring>

#include "config.h"

namespace {

// Bounded Stream wrapper for Content-Length responses so ArduinoJson streams
// directly from the TLS socket without reading past the response boundary,
// preserving HTTP/1.1 keep-alive alignment.
class BoundedReadStream : public Stream {
 public:
  BoundedReadStream(Stream& inner, int contentLength)
      : inner_(inner), remaining_(contentLength) {}

  int available() override {
    if (remaining_ <= 0) {
      return 0;
    }
    int avail = inner_.available();
    return avail > remaining_ ? remaining_ : avail;
  }

  int read() override {
    if (remaining_ <= 0) {
      return -1;
    }
    int b = inner_.read();
    if (b >= 0) {
      --remaining_;
    }
    return b;
  }

  size_t readBytes(char* buffer, size_t length) override {
    if (remaining_ <= 0 || length == 0) {
      return 0;
    }
    size_t toRead = length;
    if (toRead > static_cast<size_t>(remaining_)) {
      toRead = static_cast<size_t>(remaining_);
    }
    size_t got = inner_.readBytes(buffer, toRead);
    remaining_ -= static_cast<int>(got);
    return got;
  }

  int peek() override {
    return remaining_ > 0 ? inner_.peek() : -1;
  }

  size_t write(uint8_t) override {
    return 0;
  }

  bool drainRemaining(uint32_t timeoutMs) {
    uint32_t start = millis();
    char discard[64];
    while (remaining_ > 0) {
      size_t want = remaining_ > static_cast<int>(sizeof(discard))
                      ? sizeof(discard)
                      : static_cast<size_t>(remaining_);
      size_t got = readBytes(discard, want);
      if (got == 0) {
        if (millis() - start >= timeoutMs) {
          return false;
        }
        delay(1);
      }
    }
    return true;
  }

 private:
  Stream& inner_;
  int remaining_;
};

// Fixed-capacity Stream sink used with HTTPClient::writeToStream() to decode
// Transfer-Encoding: chunked responses without String heap allocations.
class FixedBufferStream : public Stream {
 public:
  FixedBufferStream(char* buf, size_t capacity)
      : buf_(buf), capacity_(capacity), length_(0), overflowed_(false) {}

  int available() override { return 0; }
  int read() override { return -1; }
  int peek() override { return -1; }

  size_t write(uint8_t b) override {
    if (length_ < capacity_) {
      buf_[length_++] = static_cast<char>(b);
      return 1;
    }
    overflowed_ = true;
    return 0;
  }

  size_t write(const uint8_t* data, size_t size) override {
    if (data == nullptr || size == 0) {
      return 0;
    }
    size_t space = capacity_ - length_;
    if (size > space) {
      overflowed_ = true;
      size = space;
    }
    if (size > 0) {
      std::memcpy(buf_ + length_, data, size);
      length_ += size;
    }
    return size;
  }

  const char* data() const { return buf_; }
  size_t length() const { return length_; }
  bool overflowed() const { return overflowed_; }

 private:
  char* buf_;
  size_t capacity_;
  size_t length_;
  bool overflowed_;
};

}  // namespace

extern const uint8_t kRootCaCrtBundleStart[] asm("_binary_x509_crt_bundle_start");
extern const uint8_t kRootCaCrtBundleEnd[] asm("_binary_x509_crt_bundle_end");

void StcpClient::begin() {
  // Verify stcp.pt (DigiCert Global Root G2) against ESP-IDF's built-in root CA bundle.
  client_.setCACertBundle(
      kRootCaCrtBundleStart,
      static_cast<size_t>(kRootCaCrtBundleEnd - kRootCaCrtBundleStart));
  http_.setReuse(true);
  http_.setTimeout(HTTP_TIMEOUT_MS);
  http_.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
}

void StcpClient::resetConnection() {
  http_.end();
  client_.stop();
  hasActiveConn_ = false;
}

bool StcpClient::fetchStop(const char* stopCode, StopSchedule& out) {
  if (stopCode == nullptr || stopCode[0] == '\0') {
    return false;
  }
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("WiFi not connected!");
    return false;
  }

  char url[128];
  int written = std::snprintf(url, sizeof(url), "%s%s/realtime", API_BASE, stopCode);
  if (written <= 0 || static_cast<size_t>(written) >= sizeof(url)) {
    Serial.println("URL buffer overflow!");
    return false;
  }

  // Proactively recycle TLS sockets that have sat idle longer than Apache's
  // KeepAliveTimeout so we don't pay a stale-socket -5 error on the next cycle.
  if (hasActiveConn_ && (millis() - lastActivityMs_ >= KEEP_ALIVE_IDLE_MAX_MS)) {
    resetConnection();
  }

  Serial.printf("Fetching: %s\n", url);

  uint32_t fetchStartMs = millis();
  bool usedReusedConn = false;
  int httpCode = 0;
  for (int attempt = 0; attempt < 2; ++attempt) {
    bool wasReused = hasActiveConn_;
    if (!http_.begin(client_, url)) {
      Serial.println("HTTP begin failed");
      resetConnection();
      return false;
    }

    http_.addHeader("Accept", "application/json");
    http_.addHeader("Accept-Encoding", "identity");

    httpCode = http_.GET();
    if (httpCode == HTTP_CODE_OK) {
      usedReusedConn = wasReused;
      break;
    }

    Serial.printf("HTTP Error: %d\n", httpCode);
    if (httpCode < 0) {
      resetConnection();
      if (wasReused && attempt == 0) {
        Serial.println("Retrying on fresh TLS connection...");
        continue;
      }
    } else {
      http_.end();
      hasActiveConn_ = false;
    }
    return false;
  }

  bool parsed = false;
  bool keepAliveClean = true;
  int contentLength = http_.getSize();

  if (contentLength > 0) {
    // Fixed Content-Length: stream directly from TLS socket into filtered ArduinoJson.
    BoundedReadStream bodyStream(http_.getStream(), contentLength);
    parsed = parseStopRealtimeStream(bodyStream, out);
    keepAliveClean = bodyStream.drainRemaining(1000);
  } else {
    // Chunked transfer encoding: let HTTPClient decode chunks into our reusable fixed buffer.
    FixedBufferStream rxStream(rxBuf_, sizeof(rxBuf_));
    int bytesWritten = http_.writeToStream(&rxStream);
    if (bytesWritten > 0 && !rxStream.overflowed()) {
      parsed = parseStopRealtimeJson(rxStream.data(), rxStream.length(), out);
    } else {
      Serial.printf("Chunked read failed (bytes=%d, overflow=%d)\n",
                    bytesWritten, rxStream.overflowed() ? 1 : 0);
      keepAliveClean = false;
    }
  }

  if (parsed && keepAliveClean) {
    http_.end();
    hasActiveConn_ = true;
    lastActivityMs_ = millis();
  } else {
    resetConnection();
  }

  if (!parsed) {
    Serial.println("JSON parse error");
    return false;
  }

  Serial.printf("Fetched %s (%s) in %lu ms (%s, %d arrivals)\n",
                stopCode,
                out.stopName,
                static_cast<unsigned long>(millis() - fetchStartMs),
                usedReusedConn ? "reused" : "fresh",
                out.arrivalCount);
  for (int i = 0; i < out.arrivalCount; ++i) {
    const BusArrival& bus = out.arrivals[i];
    Serial.printf("  %s -> %s in %d min (%s)\n",
                  bus.route, bus.headsign, bus.minutes, bus.status);
  }

  return true;
}
