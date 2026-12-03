#include <cstdio>
#include <cstring>
#include <string>

#include "stcp_parser.h"

namespace {

int gFailures = 0;

void expectTrue(bool cond, const char* expr, int line) {
  if (!cond) {
    std::fprintf(stderr, "FAIL [line %d]: expected true: %s\n", line, expr);
    ++gFailures;
  }
}

void expectEqInt(int actual, int expected, const char* label, int line) {
  if (actual != expected) {
    std::fprintf(stderr, "FAIL [line %d] %s: expected %d, got %d\n",
                 line, label, expected, actual);
    ++gFailures;
  }
}

void expectEqStr(const char* actual, const char* expected, const char* label, int line) {
  if (std::strcmp(actual, expected) != 0) {
    std::fprintf(stderr, "FAIL [line %d] %s: expected \"%s\", got \"%s\"\n",
                 line, label, expected, actual);
    ++gFailures;
  }
}

#define EXPECT_TRUE(cond) expectTrue((cond), #cond, __LINE__)
#define EXPECT_EQ(actual, expected) expectEqInt((actual), (expected), #actual, __LINE__)
#define EXPECT_STREQ(actual, expected) expectEqStr((actual), (expected), #actual, __LINE__)

void testValidRealtimePayload() {
  const char* json = R"json({
    "stop_id": "STLZ1",
    "stop_name": "Sta. Luzia",
    "last_updated": "2026-07-17T18:24:36+00:00",
    "arrivals": [
      {
        "route_short_name": "300",
        "trip_headsign": "Aliados - H.S.João",
        "arrival_minutes": 5,
        "status": "ON_TIME",
        "route_color": "#417DBD"
      },
      {
        "route_short_name": "202",
        "trip_headsign": "Passeio Alegre",
        "arrival_minutes": 0,
        "status": "ON_TIME",
        "route_color": "#000000"
      },
      {
        "route_short_name": "500",
        "trip_headsign": "Matosinhos (Mercado)",
        "arrival_minutes": -2,
        "status": "DELAYED",
        "route_color": "#112233"
      }
    ]
  })json";

  StopSchedule schedule = {};
  EXPECT_TRUE(parseStopRealtimeJson(json, std::strlen(json), schedule));
  EXPECT_STREQ(schedule.stopName, "Sta. Luzia");
  // Summer time (WEST = UTC+1)
  EXPECT_STREQ(schedule.lastUpdated, "19:24");
  EXPECT_EQ(schedule.arrivalCount, 3);

  EXPECT_STREQ(schedule.arrivals[0].route, "300");
  EXPECT_STREQ(schedule.arrivals[0].headsign, "Aliados - H.S.João");
  EXPECT_EQ(schedule.arrivals[0].minutes, 5);
  EXPECT_STREQ(schedule.arrivals[0].status, "ON_TIME");
  EXPECT_STREQ(schedule.arrivals[0].color, "#417DBD");

  EXPECT_EQ(schedule.arrivals[1].minutes, 0);
  EXPECT_EQ(schedule.arrivals[2].minutes, -2);
}

void testNullAndMissingFields() {
  const char* json = R"({
    "stop_name": null,
    "last_updated": null,
    "arrivals": [
      {
        "route_short_name": null,
        "trip_headsign": null,
        "arrival_minutes": null,
        "status": null,
        "route_color": null
      },
      {}
    ]
  })";

  StopSchedule schedule = {};
  EXPECT_TRUE(parseStopRealtimeJson(json, std::strlen(json), schedule));
  EXPECT_STREQ(schedule.stopName, "");
  EXPECT_STREQ(schedule.lastUpdated, "");
  EXPECT_EQ(schedule.arrivalCount, 2);

  for (int i = 0; i < 2; ++i) {
    EXPECT_STREQ(schedule.arrivals[i].route, "");
    EXPECT_STREQ(schedule.arrivals[i].headsign, "");
    EXPECT_STREQ(schedule.arrivals[i].status, "");
    EXPECT_STREQ(schedule.arrivals[i].color, "");
    EXPECT_EQ(schedule.arrivals[i].minutes, ARRIVAL_MINUTES_UNKNOWN);
  }
}

void testEmptyAndOverflowArrivals() {
  const char* emptyJson = R"({"stop_name": "Pça. da República", "last_updated": "2026-01-17T08:00:00+00:00", "arrivals": []})";
  StopSchedule schedule = {};
  EXPECT_TRUE(parseStopRealtimeJson(emptyJson, std::strlen(emptyJson), schedule));
  EXPECT_STREQ(schedule.stopName, "Pça. da República");
  EXPECT_STREQ(schedule.lastUpdated, "08:00");
  EXPECT_EQ(schedule.arrivalCount, 0);

  // Build payload with 12 arrivals + non-object entries to test capping at MAX_ARRIVALS (10)
  std::string manyJson = R"({"stop_name":"Trindade","last_updated":"2026-01-17T09:15:00Z","arrivals":[null,"bad",)";
  for (int i = 0; i < 12; ++i) {
    if (i > 0) manyJson += ",";
    manyJson += R"({"route_short_name":")" + std::to_string(200 + i) +
                R"(","trip_headsign":"Destino","arrival_minutes":)" + std::to_string(i + 1) + "}";
  }
  manyJson += "]}";

  EXPECT_TRUE(parseStopRealtimeJson(manyJson.c_str(), manyJson.size(), schedule));
  EXPECT_EQ(schedule.arrivalCount, static_cast<int>(MAX_ARRIVALS));
  EXPECT_STREQ(schedule.arrivals[0].route, "200");
  EXPECT_STREQ(schedule.arrivals[MAX_ARRIVALS - 1].route, "209");
  EXPECT_EQ(schedule.arrivals[MAX_ARRIVALS - 1].minutes, 10);
}

void testMalformedJsonPreservesExistingSchedule() {
  StopSchedule schedule = {};
  std::strcpy(schedule.stopName, "Existing Stop");
  schedule.arrivalCount = 1;

  EXPECT_TRUE(!parseStopRealtimeJson(nullptr, 0, schedule));
  EXPECT_TRUE(!parseStopRealtimeJson("", 0, schedule));
  EXPECT_TRUE(!parseStopRealtimeJson("{broken", 7, schedule));
  EXPECT_TRUE(!parseStopRealtimeJson("[]", 2, schedule));
  EXPECT_TRUE(!parseStopRealtimeJson("null", 4, schedule));

  EXPECT_STREQ(schedule.stopName, "Existing Stop");
  EXPECT_EQ(schedule.arrivalCount, 1);
}

}  // namespace

int main() {
  testValidRealtimePayload();
  testNullAndMissingFields();
  testEmptyAndOverflowArrivals();
  testMalformedJsonPreservesExistingSchedule();

  if (gFailures > 0) {
    std::fprintf(stderr, "%d test(s) failed.\n", gFailures);
    return 1;
  }
  std::printf("All stcp_parser tests passed.\n");
  return 0;
}
