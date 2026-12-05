#ifndef CONFIG_STORE_H
#define CONFIG_STORE_H

#include "runtime_config.h"

enum class ConfigSource : uint8_t {
  Defaults = 0,
  Nvs,
  SdImported
};

// Loads runtime configuration using the layered fallback chain:
// 1. Compile-time defaults (config.h + credentials.h)
// 2. NVS (Preferences namespace "buscfg") if saved
// 3. Optional microSD /config.json import at boot when its content hash differs
//    from the last imported SD hash (automatically persisted into NVS and
//    unmounted immediately so SD draws no power during normal operation).
ConfigSource loadRuntimeConfig(
    cfg::RuntimeConfig& outConfig,
    const char* defaultSsid,
    const char* defaultPassword);

// Persists the full RuntimeConfig JSON (including Wi-Fi password) into NVS.
bool saveRuntimeConfigToNvs(const cfg::RuntimeConfig& config);

// Clears saved runtime config from NVS (restoring compile-time defaults).
bool clearRuntimeConfigInNvs();

#endif  // CONFIG_STORE_H
