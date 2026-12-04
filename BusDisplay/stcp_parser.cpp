#include "stcp_parser.h"

#include <ArduinoJson.h>
#include <cmath>

#include "text_utils.h"

namespace {

bool extractNumericDouble(JsonVariantConst var, double& outValue) {
  if (var.is<bool>()) {
    return false;
  }
  if (var.is<int>()) {
    outValue = static_cast<double>(var.as<int>());
    return true;
  }
  if (var.is<double>()) {
    double v = var.as<double>();
    if (!std::isfinite(v)) {
      return false;
    }
    outValue = v;
    return true;
  }
  return false;
}

void buildStopRealtimeFilter(JsonDocument& filter) {
  filter["stop_name"] = true;
  filter["last_updated"] = true;
  filter["data_source"] = true;
  JsonObject arrivalFilter = filter["arrivals"].add<JsonObject>();
  arrivalFilter["route_short_name"] = true;
  arrivalFilter["route_long_name"] = true;
  arrivalFilter["trip_headsign"] = true;
  arrivalFilter["arrival_minutes"] = true;
  arrivalFilter["delay_minutes"] = true;
  arrivalFilter["status"] = true;
  arrivalFilter["route_color"] = true;
}

bool populateStopSchedule(const JsonDocument& doc, StopSchedule& out) {
  if (!doc.is<JsonObjectConst>()) {
    return false;
  }

  StopSchedule parsed = {};

  copyUtf8Safe(parsed.stopName, sizeof(parsed.stopName), doc["stop_name"] | "");
  copyUtf8Safe(parsed.dataSource, sizeof(parsed.dataSource), doc["data_source"] | "");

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

      const char* routeShort = arrival["route_short_name"] | "";
      const char* routeName =
        (routeShort[0] != '\0') ? routeShort : (arrival["route_long_name"] | "");
      copyUtf8Safe(dst.route, sizeof(dst.route), routeName);

      copyUtf8Safe(dst.headsign, sizeof(dst.headsign), arrival["trip_headsign"] | "");
      copyUtf8Safe(dst.status, sizeof(dst.status), arrival["status"] | "");
      copyUtf8Safe(dst.color, sizeof(dst.color), arrival["route_color"] | "");

      double minutesNum = 0.0;
      if (extractNumericDouble(arrival["arrival_minutes"], minutesNum)) {
        dst.minutes = static_cast<int>(std::lround(minutesNum));
      } else {
        dst.minutes = ARRIVAL_MINUTES_UNKNOWN;
      }

      double delayNum = 0.0;
      if (extractNumericDouble(arrival["delay_minutes"], delayNum)) {
        dst.delayMinutes = static_cast<float>(delayNum);
        dst.hasDelay = true;
      } else {
        dst.delayMinutes = 0.0f;
        dst.hasDelay = false;
      }

      parsed.arrivalCount++;
    }
  }

  out = parsed;
  return true;
}

}  // namespace

bool parseStopRealtimeJson(const char* json, size_t len, StopSchedule& out) {
  if (json == nullptr || len == 0) {
    return false;
  }

  JsonDocument filter;
  buildStopRealtimeFilter(filter);

  JsonDocument doc;
  DeserializationError error =
    deserializeJson(doc, json, len, DeserializationOption::Filter(filter));
  if (error) {
    return false;
  }

  return populateStopSchedule(doc, out);
}

#ifdef ARDUINO
bool parseStopRealtimeStream(Stream& stream, StopSchedule& out) {
  JsonDocument filter;
  buildStopRealtimeFilter(filter);

  JsonDocument doc;
  DeserializationError error =
    deserializeJson(doc, stream, DeserializationOption::Filter(filter));
  if (error) {
    return false;
  }

  return populateStopSchedule(doc, out);
}
#else
bool parseStopRealtimeStream(std::istream& stream, StopSchedule& out) {
  JsonDocument filter;
  buildStopRealtimeFilter(filter);

  JsonDocument doc;
  DeserializationError error =
    deserializeJson(doc, stream, DeserializationOption::Filter(filter));
  if (error) {
    return false;
  }

  return populateStopSchedule(doc, out);
}
#endif
