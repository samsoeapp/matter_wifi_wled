/*
 * Matter WiFi WLED Bridge - Settings of the Bridge Itself
 *
 * The PIN of the settings page and the log level, stored in NVS. What is
 * shared with smart home apps is in config_store.h.
 */

#pragma once

#include "pin_guard.h"

#include <esp_log.h>

// Load the settings and apply the log level. Call once from setup().
void bridgeSettingsSetup();

const char* settingsPin();
bool settingsPinIsDefault();
bool saveSettingsPin(const char* pin);

// ESP_LOG_ERROR, ESP_LOG_WARN or ESP_LOG_INFO
esp_log_level_t settingsLogLevel();
bool saveLogLevel(int level);

// Back to the defaults, after a restart
void eraseBridgeSettings();
