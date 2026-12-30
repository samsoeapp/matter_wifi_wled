/*
 * Matter WiFi WLED Bridge - Settings of the Bridge Itself, Implementation
 */

#include "bridge_settings.h"

#include <Arduino.h>
#include <Preferences.h>

static const char* const NVS_NAMESPACE = "mtwled_set";
static const char* const DEFAULT_PIN = "0000";

static char sPin[PIN_MAX_LENGTH + 1] = "0000";
static esp_log_level_t sLogLevel = ESP_LOG_INFO;

static bool isLogLevel(int level) {
  return level >= ESP_LOG_ERROR && level <= ESP_LOG_INFO;
}

void bridgeSettingsSetup() {
  Preferences p;
  if (p.begin(NVS_NAMESPACE, false)) {
    String pin = p.getString("pin", DEFAULT_PIN);
    int level = p.getUChar("logLevel", ESP_LOG_INFO);
    p.end();
    if (isValidPin(pin.c_str())) strlcpy(sPin, pin.c_str(), sizeof(sPin));
    if (isLogLevel(level)) sLogLevel = static_cast<esp_log_level_t>(level);
  }
  esp_log_level_set("*", sLogLevel);
}

const char* settingsPin() {
  return sPin;
}

bool settingsPinIsDefault() {
  return strcmp(sPin, DEFAULT_PIN) == 0;
}

bool saveSettingsPin(const char* pin) {
  if (!isValidPin(pin)) return false;
  Preferences p;
  if (!p.begin(NVS_NAMESPACE, false)) return false;
  bool saved = p.putString("pin", pin) > 0;
  p.end();
  if (saved) strlcpy(sPin, pin, sizeof(sPin));
  return saved;
}

esp_log_level_t settingsLogLevel() {
  return sLogLevel;
}

bool saveLogLevel(int level) {
  if (!isLogLevel(level)) return false;
  Preferences p;
  if (!p.begin(NVS_NAMESPACE, false)) return false;
  bool saved = p.putUChar("logLevel", level) > 0;
  p.end();
  if (!saved) return false;
  sLogLevel = static_cast<esp_log_level_t>(level);
  esp_log_level_set("*", sLogLevel);
  return true;
}

void eraseBridgeSettings() {
  Preferences p;
  if (!p.begin(NVS_NAMESPACE, false)) return;
  p.clear();
  p.end();
}
