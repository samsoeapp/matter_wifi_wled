/*
 * Matter WiFi WLED Bridge - Configuration Storage
 *
 * Stores light definitions and WiFi credentials in NVS (Preferences).
 * Each light has: name, type (RGB/RGBW), and a WLED device host/port.
 */

#pragma once

#include <Arduino.h>
#include <Preferences.h>
#include <ArduinoJson.h>

#ifndef MAX_LIGHTS
  #define MAX_LIGHTS 16
#endif

// WLED presets exposed as switches, all lights together. Every one is a Matter
// endpoint and costs RAM.
#ifndef MAX_PRESETS
  #define MAX_PRESETS 8
#endif

// Preset endpoints get their own ID range, so adding lights never shifts them
static const uint16_t PRESET_ENDPOINT_BASE = 1000;

enum LightType : uint8_t {
  LIGHT_TYPE_RGB  = 3,
  LIGHT_TYPE_RGBW = 4,
};

struct LightConfig {
  bool     active;
  char     name[32];
  LightType type;
  char     wledHost[64];    // IP address or hostname of WLED device
  uint16_t wledPort;        // HTTP port (default 80)
  char     mac[18];         // MAC address of WLED device (e.g. "AA:BB:CC:DD:EE:FF")
};

// A WLED preset that is exposed as an on/off switch
struct PresetConfig {
  uint8_t  light;           // index of the light it belongs to
  uint8_t  presetId;        // WLED preset ID (1-250)
  uint16_t endpointId;      // Matter endpoint ID, never reused
  char     name[33];
};

// Current state of a light (set by Matter, read by WLED output)
struct LightState {
  bool     powerOn;
  uint8_t  brightness;   // 0-254
  uint8_t  red;
  uint8_t  green;
  uint8_t  blue;
  uint8_t  white;        // only used for RGBW
  float    colorX;       // CIE 1931 x (0.0-1.0), last received from Matter
  float    colorY;       // CIE 1931 y (0.0-1.0), last received from Matter

  // Transition support: when a transition is active, we interpolate from
  // start values to current (target) values over the transition period.
  // All times in milliseconds (from millis()).
  bool     transitioning;
  uint32_t transitionStart;   // millis() when transition began
  uint32_t transitionEnd;     // millis() when transition should finish
  uint8_t  startBrightness;
  uint8_t  startRed;
  uint8_t  startGreen;
  uint8_t  startBlue;
  uint8_t  startWhite;
};

class ConfigStore {
public:
  void begin();

  // Light configuration
  uint8_t getLightCount() const { return lightCount; }
  const LightConfig& getLight(uint8_t index) const { return lights[index]; }
  LightConfig& getLightMut(uint8_t index) { return lights[index]; }

  // Presets exposed as switches
  uint8_t getPresetCount() const { return presetCount; }
  const PresetConfig& getPreset(uint8_t index) const { return presets[index]; }
  uint16_t getNextPresetEndpoint() const { return nextPresetEndpoint; }

  // Add a light with defaults, returns index or -1 if full
  int addLight(const char* name, LightType type, const char* wledHost, uint16_t wledPort = 80);

  // Remove a light by index, shifts remaining lights down
  bool removeLight(uint8_t index);

  // Update a light's config
  bool updateLight(uint8_t index, const LightConfig& cfg);

  // Persist all config to NVS
  void save();

  // Load config from NVS
  void load();

  // Export config as JSON (for web UI)
  void toJson(JsonDocument& doc) const;

  // Import config from JSON (from web UI)
  bool fromJson(const JsonDocument& doc);

  // Reset to factory defaults (clears all lights and WiFi config)
  void factoryReset();

private:
  Preferences prefs;
  uint8_t lightCount = 0;
  LightConfig lights[MAX_LIGHTS] = {};

  uint8_t presetCount = 0;
  PresetConfig presets[MAX_PRESETS] = {};
  uint16_t nextPresetEndpoint = PRESET_ENDPOINT_BASE;

  void savePresets();
  void loadPresets();
  bool validPresetEndpoint(uint16_t id) const;
};

extern ConfigStore configStore;
