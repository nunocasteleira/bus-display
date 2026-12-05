#include "config_store.h"

#include <Arduino.h>
#include <Preferences.h>
#include <SD.h>
#include <SPI.h>

#include "config.h"

namespace {

constexpr const char* NVS_NAMESPACE = "buscfg";
constexpr const char* NVS_KEY_CONFIG = "config";
constexpr const char* NVS_KEY_SD_HASH = "sd_hash";
constexpr const char* NVS_KEY_SD_HASH_SET = "sd_set";
constexpr size_t MAX_CONFIG_JSON_BYTES = 2048;

bool saveConfigAndOptionalSdHash(
    const cfg::RuntimeConfig& config, bool updateSdHash, uint64_t sdHash) {
  static char jsonBuf[MAX_CONFIG_JSON_BYTES];
  size_t len = cfg::serializeConfigJson(config, jsonBuf, sizeof(jsonBuf), true);
  if (len == 0) {
    Serial.println("ERROR: Failed to serialize runtime config for NVS");
    return false;
  }

  Preferences prefs;
  if (!prefs.begin(NVS_NAMESPACE, false)) {
    Serial.println("ERROR: Failed to open NVS namespace for writing");
    return false;
  }

  size_t written = prefs.putString(NVS_KEY_CONFIG, jsonBuf);
  bool ok = (written == len);
  if (ok && updateSdHash) {
    prefs.putULong64(NVS_KEY_SD_HASH, sdHash);
    prefs.putBool(NVS_KEY_SD_HASH_SET, true);
  }
  prefs.end();

  if (!ok) {
    Serial.println("ERROR: Failed to write runtime config to NVS");
  }
  return ok;
}

}  // namespace

ConfigSource loadRuntimeConfig(
    cfg::RuntimeConfig& outConfig,
    const char* defaultSsid,
    const char* defaultPassword) {
  outConfig = cfg::makeDefaultConfig(defaultSsid, defaultPassword);
  ConfigSource source = ConfigSource::Defaults;

  bool hasStoredSdHash = false;
  uint64_t storedSdHash = 0;

  Preferences prefs;
  if (prefs.begin(NVS_NAMESPACE, true)) {
    if (prefs.isKey(NVS_KEY_CONFIG)) {
      String saved = prefs.getString(NVS_KEY_CONFIG, "");
      if (saved.length() > 0) {
        cfg::ConfigApplyResult res =
            cfg::applyConfigJson(outConfig, saved.c_str(), saved.length());
        if (res.ok) {
          source = ConfigSource::Nvs;
          Serial.printf("Config: loaded from NVS (%d pages, update=%lus, cycle=%lus)\n",
                        outConfig.numPages,
                        static_cast<unsigned long>(outConfig.updateIntervalSec),
                        static_cast<unsigned long>(outConfig.cycleIntervalSec));
        } else {
          Serial.printf("WARNING: Ignoring invalid NVS config (%s)\n", res.error);
        }
      }
    }
    hasStoredSdHash = prefs.getBool(NVS_KEY_SD_HASH_SET, false);
    if (hasStoredSdHash) {
      storedSdHash = prefs.getULong64(NVS_KEY_SD_HASH, 0);
    }
    prefs.end();
  }

  // Optional one-shot microSD /config.json import at boot.
  SPIClass sdSpi(HSPI);
  sdSpi.begin(SD_SCK_PIN, SD_MISO_PIN, SD_MOSI_PIN, SD_CS_PIN);
  if (SD.begin(SD_CS_PIN, sdSpi, 4000000)) {
    if (SD.exists(SD_CONFIG_PATH)) {
      File f = SD.open(SD_CONFIG_PATH, FILE_READ);
      if (f) {
        size_t fileSize = static_cast<size_t>(f.size());
        if (fileSize > 0 && fileSize < MAX_CONFIG_JSON_BYTES) {
          static char sdBuf[MAX_CONFIG_JSON_BYTES];
          size_t readLen = f.readBytes(sdBuf, fileSize);
          sdBuf[readLen] = '\0';
          uint64_t fileHash = cfg::computeContentHash(sdBuf, readLen);

          if (!hasStoredSdHash || fileHash != storedSdHash) {
            cfg::ConfigApplyResult res = cfg::applyConfigJson(outConfig, sdBuf, readLen);
            if (res.ok) {
              saveConfigAndOptionalSdHash(outConfig, true, fileHash);
              source = ConfigSource::SdImported;
              Serial.printf("Config: imported new SD %s (%d pages)\n",
                            SD_CONFIG_PATH, outConfig.numPages);
            } else {
              Serial.printf("WARNING: SD %s invalid (%s)\n", SD_CONFIG_PATH, res.error);
            }
          } else {
            Serial.printf("Config: SD %s unchanged since last import (keeping NVS)\n",
                          SD_CONFIG_PATH);
          }
        } else {
          Serial.printf("WARNING: SD %s size out of range (%u B)\n",
                        SD_CONFIG_PATH, static_cast<unsigned>(fileSize));
        }
        f.close();
      }
    }
    SD.end();
  }
  sdSpi.end();

  if (source == ConfigSource::Defaults) {
    Serial.printf("Config: using compile-time defaults (%d pages)\n", outConfig.numPages);
  }
  return source;
}

bool saveRuntimeConfigToNvs(const cfg::RuntimeConfig& config) {
  return saveConfigAndOptionalSdHash(config, false, 0);
}

bool clearRuntimeConfigInNvs() {
  Preferences prefs;
  if (!prefs.begin(NVS_NAMESPACE, false)) {
    return false;
  }
  bool ok = true;
  if (prefs.isKey(NVS_KEY_CONFIG)) {
    ok = prefs.remove(NVS_KEY_CONFIG);
  }
  prefs.end();
  return ok;
}
