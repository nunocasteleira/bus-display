#include <cassert>
#include <cstdio>
#include <cstring>

#include "runtime_config.h"

namespace {

void testDefaults() {
  cfg::RuntimeConfig c = cfg::makeDefaultConfig("MyNet", "MySecret");
  assert(c.numPages == NUM_PAGES);
  assert(std::strcmp(c.stopPairs[0].leftStop, "PPR2") == 0);
  assert(std::strcmp(c.stopPairs[0].rightStop, "PPR1") == 0);
  assert(std::strcmp(c.stopPairs[1].leftStop, "STLZ1") == 0);
  assert(std::strcmp(c.stopPairs[1].rightStop, "STLZ2") == 0);
  assert(c.updateIntervalSec == UPDATE_INTERVAL_MS / 1000u);
  assert(c.cycleIntervalSec == CYCLE_INTERVAL_MS / 1000u);
  assert(c.quietHoursStartHour == QUIET_HOURS_START_HOUR);
  assert(c.quietHoursStartMinute == QUIET_HOURS_START_MINUTE);
  assert(c.quietHoursEndHour == QUIET_HOURS_END_HOUR);
  assert(c.quietHoursEndMinute == QUIET_HOURS_END_MINUTE);
  assert(std::strcmp(c.wifiSsid, "MyNet") == 0);
  assert(std::strcmp(c.wifiPassword, "MySecret") == 0);
  assert(c.updateIntervalMs() == UPDATE_INTERVAL_MS);
  assert(c.cycleIntervalMs() == CYCLE_INTERVAL_MS);
  StopPair p0 = c.stopPairView(0);
  assert(std::strcmp(p0.leftStop, "PPR2") == 0);
  assert(std::strcmp(p0.rightStop, "PPR1") == 0);
}

void testSanitizeStopCode() {
  char out[cfg::STOP_CODE_MAX_LEN] = {};
  assert(cfg::sanitizeStopCode("  ppr2 \t", out, sizeof(out)));
  assert(std::strcmp(out, "PPR2") == 0);

  assert(cfg::sanitizeStopCode("st_lz-1", out, sizeof(out)));
  assert(std::strcmp(out, "ST_LZ-1") == 0);

  assert(!cfg::sanitizeStopCode("", out, sizeof(out)));
  assert(!cfg::sanitizeStopCode("   ", out, sizeof(out)));
  assert(!cfg::sanitizeStopCode("../etc", out, sizeof(out)));
  assert(!cfg::sanitizeStopCode("PPR2?x=1", out, sizeof(out)));
  assert(!cfg::sanitizeStopCode("PPR 2", out, sizeof(out)));
  assert(!cfg::sanitizeStopCode("ABCDEFGHIJKLMNOP", out, sizeof(out)));  // 16 chars >= max
}

void testTimeHelpers() {
  int h = -1;
  int m = -1;
  assert(cfg::parseTimeHHMM("01:05", h, m) && h == 1 && m == 5);
  assert(cfg::parseTimeHHMM("6:00", h, m) && h == 6 && m == 0);
  assert(cfg::parseTimeHHMM(" 23:59 ", h, m) && h == 23 && m == 59);
  assert(!cfg::parseTimeHHMM("24:00", h, m));
  assert(!cfg::parseTimeHHMM("12:60", h, m));
  assert(!cfg::parseTimeHHMM("12:5", h, m));
  assert(!cfg::parseTimeHHMM("12:05x", h, m));
  assert(!cfg::parseTimeHHMM("", h, m));

  char buf[8] = {};
  cfg::formatTimeHHMM(1, 5, buf, sizeof(buf));
  assert(std::strcmp(buf, "01:05") == 0);
}

void testApplyPartialAndFullJson() {
  cfg::RuntimeConfig c = cfg::makeDefaultConfig("HomeWiFi", "Pass1234");

  // Partial update: stop pairs + intervals only, WiFi preserved
  const char* partial = R"({
    "stop_pairs": [[" cm1 ", "cm2"], {"left": "boav1", "right": "boav2"}, ["almd1", "almd2"]],
    "update_interval_s": 45,
    "cycle_interval_s": 20,
    "quiet_hours_start": "23:30",
    "quiet_hours_end": "06:15"
  })";
  cfg::ConfigApplyResult r1 = cfg::applyConfigJson(c, partial, std::strlen(partial));
  assert(r1.ok);
  assert(r1.stopsChanged);
  assert(!r1.wifiChanged);
  assert(c.numPages == 3);
  assert(std::strcmp(c.stopPairs[0].leftStop, "CM1") == 0);
  assert(std::strcmp(c.stopPairs[0].rightStop, "CM2") == 0);
  assert(std::strcmp(c.stopPairs[1].leftStop, "BOAV1") == 0);
  assert(std::strcmp(c.stopPairs[2].rightStop, "ALMD2") == 0);
  assert(c.updateIntervalSec == 45);
  assert(c.cycleIntervalSec == 20);
  assert(c.quietHoursStartHour == 23 && c.quietHoursStartMinute == 30);
  assert(c.quietHoursEndHour == 6 && c.quietHoursEndMinute == 15);
  assert(std::strcmp(c.wifiSsid, "HomeWiFi") == 0);
  assert(std::strcmp(c.wifiPassword, "Pass1234") == 0);

  // Same SSID with empty wifi_password keeps existing password
  const char* sameSsidEmptyPass = R"({"wifi_ssid": "HomeWiFi", "wifi_password": ""})";
  cfg::ConfigApplyResult r2 =
      cfg::applyConfigJson(c, sameSsidEmptyPass, std::strlen(sameSsidEmptyPass));
  assert(r2.ok);
  assert(!r2.wifiChanged);
  assert(std::strcmp(c.wifiPassword, "Pass1234") == 0);

  // Explicit clear_wifi_password clears password
  const char* clearPass = R"({"wifi_ssid": "HomeWiFi", "clear_wifi_password": true})";
  cfg::ConfigApplyResult r3 = cfg::applyConfigJson(c, clearPass, std::strlen(clearPass));
  assert(r3.ok);
  assert(r3.wifiChanged);
  assert(c.wifiPassword[0] == '\0');

  // New SSID with new password updates both
  const char* newWifi = R"({"wifi_ssid": "Office WiFi", "wifi_password": "NewSecret!"})";
  cfg::ConfigApplyResult r4 = cfg::applyConfigJson(c, newWifi, std::strlen(newWifi));
  assert(r4.ok);
  assert(r4.wifiChanged);
  assert(std::strcmp(c.wifiSsid, "Office WiFi") == 0);
  assert(std::strcmp(c.wifiPassword, "NewSecret!") == 0);

  // New SSID with empty password allows open network
  const char* openWifi = R"({"wifi_ssid": "CafeFree", "wifi_password": ""})";
  cfg::ConfigApplyResult r5 = cfg::applyConfigJson(c, openWifi, std::strlen(openWifi));
  assert(r5.ok);
  assert(r5.wifiChanged);
  assert(std::strcmp(c.wifiSsid, "CafeFree") == 0);
  assert(c.wifiPassword[0] == '\0');
}

void testAtomicValidationRejectsBadInput() {
  cfg::RuntimeConfig orig = cfg::makeDefaultConfig("HomeWiFi", "Pass1234");
  cfg::RuntimeConfig c = orig;

  // Invalid stop code after valid update_interval_s must NOT partially mutate config
  const char* badStop = R"({"update_interval_s": 90, "stop_pairs": [["PPR2", "../bad"]]})";
  cfg::ConfigApplyResult r1 = cfg::applyConfigJson(c, badStop, std::strlen(badStop));
  assert(!r1.ok);
  assert(r1.error[0] != '\0');
  assert(c.updateIntervalSec == orig.updateIntervalSec);
  assert(c.numPages == orig.numPages);

  // Out-of-range interval
  const char* badInterval = R"({"update_interval_s": 5})";
  assert(!cfg::applyConfigJson(c, badInterval, std::strlen(badInterval)).ok);

  // Empty stop_pairs
  const char* emptyStops = R"({"stop_pairs": []})";
  assert(!cfg::applyConfigJson(c, emptyStops, std::strlen(emptyStops)).ok);

  // Too many stop_pairs (> 8)
  const char* tooMany = R"({"stop_pairs":[["A1","A2"],["B1","B2"],["C1","C2"],["D1","D2"],["E1","E2"],["F1","F2"],["G1","G2"],["H1","H2"],["I1","I2"]]})";
  assert(!cfg::applyConfigJson(c, tooMany, std::strlen(tooMany)).ok);

  // Bad quiet hours
  const char* badQuiet = R"({"quiet_hours_start": "25:00"})";
  assert(!cfg::applyConfigJson(c, badQuiet, std::strlen(badQuiet)).ok);

  // Empty SSID
  const char* emptySsid = R"({"wifi_ssid": ""})";
  assert(!cfg::applyConfigJson(c, emptySsid, std::strlen(emptySsid)).ok);

  // Malformed JSON
  const char* broken = "{not json";
  assert(!cfg::applyConfigJson(c, broken, std::strlen(broken)).ok);

  // Original config completely intact
  assert(std::memcmp(&c, &orig, sizeof(c)) == 0);
}

void testSerializeRoundTripAndSecretRedaction() {
  cfg::RuntimeConfig orig = cfg::makeDefaultConfig("HomeWiFi", "SuperSecret99");
  char nvsBuf[1024] = {};
  size_t nvsLen = cfg::serializeConfigJson(orig, nvsBuf, sizeof(nvsBuf), true);
  assert(nvsLen > 0);
  assert(std::strstr(nvsBuf, "SuperSecret99") != nullptr);

  // Round-trip from NVS JSON into blank config
  cfg::RuntimeConfig restored = {};
  cfg::ConfigApplyResult res = cfg::applyConfigJson(restored, nvsBuf, nvsLen);
  assert(res.ok);
  assert(restored.numPages == orig.numPages);
  assert(std::strcmp(restored.wifiSsid, "HomeWiFi") == 0);
  assert(std::strcmp(restored.wifiPassword, "SuperSecret99") == 0);

  // Public API JSON must redact wifi_password and include wifi_password_set
  char apiBuf[1024] = {};
  size_t apiLen = cfg::serializeConfigJson(orig, apiBuf, sizeof(apiBuf), false);
  assert(apiLen > 0);
  assert(std::strstr(apiBuf, "SuperSecret99") == nullptr);
  assert(std::strstr(apiBuf, "\"wifi_password_set\":true") != nullptr);

  // Tiny buffer returns 0 safely
  char tiny[8] = {};
  assert(cfg::serializeConfigJson(orig, tiny, sizeof(tiny), false) == 0);
}

void testFirmwareMagicAndQrHelpers() {
  const uint8_t validBin[4] = {0xE9, 0x04, 0x02, 0x20};
  const uint8_t invalidBin[4] = {'<', 'h', 't', 'm'};
  assert(cfg::isValidEsp32FirmwareHeader(validBin, sizeof(validBin)));
  assert(!cfg::isValidEsp32FirmwareHeader(invalidBin, sizeof(invalidBin)));
  assert(!cfg::isValidEsp32FirmwareHeader(nullptr, 0));

  char qr[128] = {};
  assert(cfg::formatWifiQrPayload("BusDisplay-Setup", "12345678", qr, sizeof(qr)) > 0);
  assert(std::strcmp(qr, "WIFI:T:WPA;S:BusDisplay-Setup;P:12345678;;") == 0);

  assert(cfg::formatWifiQrPayload("My;Net:1", "a,b\\c", qr, sizeof(qr)) > 0);
  assert(std::strcmp(qr, "WIFI:T:WPA;S:My\\;Net\\:1;P:a\\,b\\\\c;;") == 0);

  assert(cfg::formatWifiQrPayload("OpenAP", "", qr, sizeof(qr)) > 0);
  assert(std::strcmp(qr, "WIFI:T:nopass;S:OpenAP;;") == 0);

  uint64_t h1 = cfg::computeContentHash("{\"a\":1}", 7);
  uint64_t h2 = cfg::computeContentHash("{\"a\":2}", 7);
  uint64_t h3 = cfg::computeContentHash("{\"a\":1}", 7);
  assert(h1 != h2);
  assert(h1 == h3);
}

}  // namespace

int main() {
  testDefaults();
  testSanitizeStopCode();
  testTimeHelpers();
  testApplyPartialAndFullJson();
  testAtomicValidationRejectsBadInput();
  testSerializeRoundTripAndSecretRedaction();
  testFirmwareMagicAndQrHelpers();
  std::printf("test_runtime_config: all assertions passed\n");
  return 0;
}
