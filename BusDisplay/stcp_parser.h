#ifndef STCP_PARSER_H
#define STCP_PARSER_H

#include <cstddef>

constexpr size_t MAX_ARRIVALS = 10;
constexpr int ARRIVAL_MINUTES_UNKNOWN = -999;

struct BusArrival {
  char route[16];
  char headsign[64];
  int minutes;
  char status[24];
  char color[16];
};

struct StopSchedule {
  char stopName[64];
  char lastUpdated[16];
  BusArrival arrivals[MAX_ARRIVALS];
  int arrivalCount;
};

// Parses an STCP `/api/stops/{id}/realtime` JSON payload into `out`.
// Uses null-safe defaults (never producing literal "null" strings), caps
// arrivals at MAX_ARRIVALS, converts `last_updated` to Porto local time
// ("HH:MM"), and sets missing/null `arrival_minutes` to ARRIVAL_MINUTES_UNKNOWN.
// Returns true on valid JSON object input; on failure `out` is left unchanged.
bool parseStopRealtimeJson(const char* json, size_t len, StopSchedule& out);

#endif  // STCP_PARSER_H
