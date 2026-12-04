#ifndef STCP_PARSER_H
#define STCP_PARSER_H

#include <cstddef>

#ifdef ARDUINO
#include <Stream.h>
#else
#include <istream>
#endif

constexpr size_t MAX_ARRIVALS = 10;
constexpr int ARRIVAL_MINUTES_UNKNOWN = -999;

struct BusArrival {
  char route[16];
  char headsign[64];
  int minutes;
  float delayMinutes;
  bool hasDelay;
  char status[24];
  char color[16];
};

struct StopSchedule {
  char stopName[64];
  char lastUpdated[16];
  char dataSource[16];
  BusArrival arrivals[MAX_ARRIVALS];
  int arrivalCount;
};

// Parses an STCP `/api/stops/{id}/realtime` JSON buffer into `out`.
// Uses an ArduinoJson filter to skip unused fields, null-safe defaults (never
// producing literal "null" strings), route_long_name fallback when
// route_short_name is empty, rounded int/float arrival_minutes, caps arrivals
// at MAX_ARRIVALS, and converts `last_updated` to Porto local time ("HH:MM").
// Returns true on valid JSON object input; on failure `out` is left unchanged.
bool parseStopRealtimeJson(const char* json, size_t len, StopSchedule& out);

#ifdef ARDUINO
// Streaming overload that deserializes directly from an Arduino Stream
// (e.g. HTTPClient::getStream()) without buffering the raw payload in a String.
bool parseStopRealtimeStream(Stream& stream, StopSchedule& out);
#else
// Host-side streaming overload for unit testing the filtered stream path.
bool parseStopRealtimeStream(std::istream& stream, StopSchedule& out);
#endif

#endif  // STCP_PARSER_H
