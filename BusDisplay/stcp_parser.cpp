#include "stcp_parser.h"

#include <ArduinoJson.h>
#include <cstring>

#include "text_utils.h"

bool parseStopRealtimeJson(const char* json, size_t len, StopSchedule& out) {
  if (json == nullptr || len == 0) {
    return false;
  }

  JsonDocument doc;
  DeserializationError error = deserializeJson(doc, json, len);
  if (error || !doc.is<JsonObject>()) {
    return false;
  }

  StopSchedule parsed = {};

  copyUtf8Safe(parsed.stopName, sizeof(parsed.stopName), doc["stop_name"] | "");

  const char* rawLastUpdated = doc["last_updated"] | "";
  if (!formatPortoTime(rawLastUpdated, parsed.lastUpdated, sizeof(parsed.lastUpdated))) {
    parsed.lastUpdated[0] = '\0';
  }

  parsed.arrivalCount = 0;
  JsonArrayConst arrivalsArray = doc["arrivals"].as<JsonArrayConst>();
  if (!arrivalsArray.isNull()) {
    for (JsonVariantConst item : arrivalsArray) {
      if (parsed.arrivalCount >= static_cast<int>(MAX_ARRIVALS)) {
        break;
      }
      if (!item.is<JsonObjectConst>()) {
        continue;
      }

      JsonObjectConst arrival = item.as<JsonObjectConst>();
      BusArrival& dst = parsed.arrivals[parsed.arrivalCount];
      copyUtf8Safe(dst.route, sizeof(dst.route), arrival["route_short_name"] | "");
      copyUtf8Safe(dst.headsign, sizeof(dst.headsign), arrival["trip_headsign"] | "");
      copyUtf8Safe(dst.status, sizeof(dst.status), arrival["status"] | "");
      copyUtf8Safe(dst.color, sizeof(dst.color), arrival["route_color"] | "");

      JsonVariantConst minutesVar = arrival["arrival_minutes"];
      if (minutesVar.is<int>()) {
        dst.minutes = minutesVar.as<int>();
      } else {
        dst.minutes = ARRIVAL_MINUTES_UNKNOWN;
      }

      parsed.arrivalCount++;
    }
  }

  out = parsed;
  return true;
}
