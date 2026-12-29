/*
 * Matter WiFi WLED Bridge - Configuration Storage
 *
 * Keeps the configuration in NVS. The web server changes it from its own task
 * while the main loop uses it, so everyone works on a copy.
 */

#pragma once

#include "bridge_config.h"

#include <Arduino.h>
#include <Preferences.h>

class ConfigStore {
public:
  // Load from NVS. Call once, before the other tasks start.
  void begin();

  // Incremented on every change
  uint32_t getRevision() const { return revision; }
  uint8_t getLightCount() const { return config.lightCount; }

  void copyTo(BridgeConfig& out);
  void toJson(JsonDocument& doc);

  // Validate and store the JSON of the web page. Returns nullptr, or an error
  // message for the user, in which case nothing changed.
  const char* replaceFromJson(JsonVariantConst json);

  // Erase the stored configuration
  void factoryReset();

private:
  BridgeConfig config = {};
  volatile uint32_t revision = 1;
  SemaphoreHandle_t mutex = nullptr;

  void load();
  void save();
};

extern ConfigStore configStore;
