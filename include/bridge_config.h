/*
 * Matter WiFi WLED Bridge - Configuration Model
 *
 * What the user configures: the WLED devices and, per device, what appears in
 * the smart home app. That can be the whole lamp, single segments and presets,
 * in any combination. Everything that appears is one Matter endpoint.
 *
 * No hardware access in here, so tests/native can run it on a PC.
 */

#pragma once

#include <ArduinoJson.h>
#include <stdint.h>

#ifndef MAX_LIGHTS
  #define MAX_LIGHTS 16
#endif

// Lamps and segments shown as a light, all devices together. Every one is a
// Matter endpoint and costs RAM. Keep the sum with MAX_PRESETS in line with
// CONFIG_ESP_MATTER_MAX_DYNAMIC_ENDPOINT_COUNT.
#ifndef MAX_SHARED_LIGHTS
  #define MAX_SHARED_LIGHTS 16
#endif

// Presets shown as a switch, all devices together
#ifndef MAX_PRESETS
  #define MAX_PRESETS 8
#endif

static const uint8_t MAX_SHARED_PARTS = MAX_SHARED_LIGHTS + MAX_PRESETS;

// Endpoint IDs below this were handed out by firmware up to 0.1.0
static const uint16_t FIRST_ENDPOINT_ID = 1000;

enum LightType : uint8_t {
  LIGHT_TYPE_RGB    = 3,
  LIGHT_TYPE_RGBW   = 4,
  LIGHT_TYPE_RGBCCT = 5,  // RGB plus warm and cool white
};

// A WLED device
struct LightConfig {
  char      name[33];
  LightType type;
  char      wledHost[64];   // IP address or hostname
  uint16_t  wledPort;
  char      mac[18];
  uint16_t  endpointId;     // of the whole lamp, kept while it isn't shared
  bool      shareLamp;      // show the whole lamp as one light
  bool      keepEffect;     // a new color leaves the running effect alone
  bool      instantOn;      // switch on without waiting for the brightness
  bool      liveUpdates;    // listen to WLED instead of only polling it
  bool      keepPreset;     // a preset stays on when only brightness changes
};

enum PartKind : uint8_t {
  PART_SEGMENT,
  PART_PRESET,
};

// A segment (shown as a light) or preset (shown as a switch) of a device
struct SharedPart {
  PartKind kind;
  uint8_t  light;           // index of the device it belongs to
  uint8_t  wledId;          // segment or preset ID in WLED
  uint16_t endpointId;      // never reused
  char     name[33];
};

struct BridgeConfig {
  uint8_t     lightCount;
  LightConfig lights[MAX_LIGHTS];
  uint8_t     partCount;
  SharedPart  parts[MAX_SHARED_PARTS];
  uint16_t    nextEndpointId;
};

// Options a device has unless the user changes them
void setDefaultOptions(LightConfig& light);

// Read the JSON of the web page. `previous` supplies the endpoint IDs of what
// was already shared, so it stays the same accessory in the smart home app.
// Returns nullptr, or what is wrong in words meant for the user.
const char* parseConfig(JsonVariantConst json, const BridgeConfig& previous, BridgeConfig& out);

void writeConfig(const BridgeConfig& config, JsonDocument& doc);

// Give lamps saved by firmware up to 0.1.0 the endpoint ID they had there.
// fromMac[i] is the ID stored for the MAC address of light i, 0 if unknown.
void adoptLegacyEndpoints(BridgeConfig& config, const uint16_t* fromMac);

// Lamps and segments shown as a light
uint8_t countSharedLights(const BridgeConfig& config);
