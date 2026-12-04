#include <cstdio>
#include <cstring>
#include <sstream>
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

void testRealCapturedPpr2Payload() {
  const char* json = R"json({"stop_id":"PPR2","stop_name":"PARQUE DA PRELADA","arrivals":[{"route_short_name":"508","route_long_name":"","route_color":"#F5D24C","route_text_color":"#000000","trip_headsign":"BOAVISTA - B.SUCESSO*","estimated_arrival_time":"2026-12-04T00:00:06+00:00","scheduled_arrival_time":null,"delay_minutes":4.7,"arrival_minutes":5,"status":"ON_TIME","vehicle_id":null,"trip_id":"508_0_2|346|D1|T11|N7"},{"route_short_name":"602","route_long_name":"","route_color":"#51a931","route_text_color":"#FFFFFF","trip_headsign":"CORDOARIA*","estimated_arrival_time":"2026-12-04T00:20:07+00:00","scheduled_arrival_time":null,"delay_minutes":0,"arrival_minutes":25,"status":"ON_TIME","vehicle_id":null,"trip_id":"602_1_2|346|D1|T6|N20"},{"route_short_name":"508","route_long_name":"","route_color":"#F5D24C","route_text_color":"#000000","trip_headsign":"BOAVISTA - B.SUCESSO*","estimated_arrival_time":"2026-12-04T00:55:25+00:00","scheduled_arrival_time":null,"delay_minutes":0,"arrival_minutes":61,"status":"ON_TIME","vehicle_id":null,"trip_id":"508_0_2|346|D1|T10|N11"}],"last_updated":"2026-12-03T23:54:18+00:00","data_source":"realtime"})json";

  StopSchedule schedule = {};
  EXPECT_TRUE(parseStopRealtimeJson(json, std::strlen(json), schedule));
  EXPECT_STREQ(schedule.stopName, "PARQUE DA PRELADA");
  EXPECT_STREQ(schedule.lastUpdated, "23:54");
  EXPECT_STREQ(schedule.dataSource, "realtime");
  EXPECT_EQ(schedule.arrivalCount, 3);

  EXPECT_STREQ(schedule.arrivals[0].route, "508");
  EXPECT_STREQ(schedule.arrivals[0].headsign, "BOAVISTA - B.SUCESSO*");
  EXPECT_EQ(schedule.arrivals[0].minutes, 5);
  EXPECT_TRUE(schedule.arrivals[0].hasDelay);
  EXPECT_TRUE(schedule.arrivals[0].delayMinutes > 4.6f && schedule.arrivals[0].delayMinutes < 4.8f);

  EXPECT_STREQ(schedule.arrivals[1].route, "602");
  EXPECT_EQ(schedule.arrivals[1].minutes, 25);

  EXPECT_EQ(schedule.arrivals[2].minutes, 61);
}

void testFloatMinutesAndRouteFallback() {
  const char* json = R"json({
    "stop_name": "Aliados",
    "last_updated": "2026-01-17T10:00:00Z",
    "data_source": "scheduled",
    "arrivals": [
      {
        "route_short_name": "",
        "route_long_name": "ZC",
        "trip_headsign": "Trindade",
        "arrival_minutes": 4.6,
        "delay_minutes": null,
        "status": "CANCELLED"
      },
      {
        "route_short_name": null,
        "route_long_name": "1M",
        "trip_headsign": "Matosinhos",
        "arrival_minutes": true,
        "delay_minutes": false
      }
    ]
  })json";

  StopSchedule schedule = {};
  EXPECT_TRUE(parseStopRealtimeJson(json, std::strlen(json), schedule));
  EXPECT_STREQ(schedule.dataSource, "scheduled");
  EXPECT_EQ(schedule.arrivalCount, 2);

  EXPECT_STREQ(schedule.arrivals[0].route, "ZC");
  EXPECT_EQ(schedule.arrivals[0].minutes, 5);
  EXPECT_TRUE(!schedule.arrivals[0].hasDelay);
  EXPECT_STREQ(schedule.arrivals[0].status, "CANCELLED");

  EXPECT_STREQ(schedule.arrivals[1].route, "1M");
  EXPECT_EQ(schedule.arrivals[1].minutes, ARRIVAL_MINUTES_UNKNOWN);
  EXPECT_TRUE(!schedule.arrivals[1].hasDelay);
}

void testStreamingParser() {
  const char* json = R"json({"stop_id":"PPR2","stop_name":"PARQUE DA PRELADA","arrivals":[{"route_short_name":"508","route_long_name":"","trip_headsign":"BOAVISTA - B.SUCESSO*","delay_minutes":4.7,"arrival_minutes":5,"status":"ON_TIME","trip_id":"508_0_2|346"}],"last_updated":"2026-12-03T23:54:18+00:00","data_source":"realtime"})json";

  std::istringstream validStream(json);
  StopSchedule schedule = {};
  EXPECT_TRUE(parseStopRealtimeStream(validStream, schedule));
  EXPECT_STREQ(schedule.stopName, "PARQUE DA PRELADA");
  EXPECT_STREQ(schedule.lastUpdated, "23:54");
  EXPECT_STREQ(schedule.dataSource, "realtime");
  EXPECT_EQ(schedule.arrivalCount, 1);
  EXPECT_STREQ(schedule.arrivals[0].route, "508");
  EXPECT_EQ(schedule.arrivals[0].minutes, 5);

  std::istringstream brokenStream("{truncated");
  EXPECT_TRUE(!parseStopRealtimeStream(brokenStream, schedule));
  EXPECT_STREQ(schedule.stopName, "PARQUE DA PRELADA");
  EXPECT_EQ(schedule.arrivalCount, 1);
}

}  // namespace

int main() {
  testValidRealtimePayload();
  testNullAndMissingFields();
  testEmptyAndOverflowArrivals();
  testMalformedJsonPreservesExistingSchedule();
  testRealCapturedPpr2Payload();
  testFloatMinutesAndRouteFallback();
  testStreamingParser();

  if (gFailures > 0) {
    std::fprintf(stderr, "%d test(s) failed.\n", gFailures);
    return 1;
  }
  std::printf("All stcp_parser tests passed.\n");
  return 0;
}
