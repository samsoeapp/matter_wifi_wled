/*
 * Matter WiFi WLED Bridge - WLED JSON Protocol
 *
 * Translates between Matter-style light commands and the JSON API of WLED, for
 * a whole lamp as well as for a single segment. Pure functions, no network.
 */

#pragma once

#include "bridge_config.h"

#include <ArduinoJson.h>
#include <stdint.h>

static const uint8_t MAX_WLED_SEGMENTS = 32;

struct WledColor {
  uint8_t r, g, b, w;
  bool operator==(const WledColor& o) const {
    return r == o.r && g == o.g && b == o.b && w == o.w;
  }
};

struct WledSegment {
  uint8_t   id;
  bool      on;
  uint8_t   bri;
  uint8_t   cct;        // 0 (warm) - 255 (cool), only for RGBCCT strips
  WledColor color;
};

// What /json/state tells, as far as the bridge uses it
struct WledState {
  bool        on;
  uint8_t     bri;      // also valid while the lamp is off
  int16_t     preset;   // -1 if none
  int16_t     playlist; // -1 if none
  uint32_t    lookHash; // effects and colors, without power and brightness
  uint8_t     segmentCount;
  WledSegment segments[MAX_WLED_SEGMENTS];
};

enum ColorChange : uint8_t {
  COLOR_UNCHANGED,
  COLOR_RGB,
  COLOR_TEMPERATURE,
};

// A command from the smart home app
struct LightCommand {
  bool        on;
  bool        setLevel;
  uint8_t     level;        // 1-254
  ColorChange colorChange;
  uint8_t     r, g, b;      // for COLOR_RGB
  uint16_t    mirek;        // for COLOR_TEMPERATURE
};

// The whole lamp or one of its segments, as a smart home app shows it
struct LightView {
  bool      on;
  uint8_t   level;          // 1-254, also valid while off
  WledColor color;
  uint16_t  mirek;          // 0 unless the light shows a color temperature
};

// Stands for the whole lamp where a segment ID is expected
static const int WHOLE_LAMP = -1;

// Limits the parsing of /json/state to what readWledState() needs
void buildStateFilter(JsonDocument& filter);
bool readWledState(JsonVariantConst json, WledState& state);

// Returns false if the segment doesn't exist
bool viewLight(const WledState& state, int segment, LightType type, LightView& view);

// Combine a command that wasn't delivered yet with the one that followed it
void mergeCommand(LightCommand& pending, const LightCommand& next);

// Work out what a command does to a lamp: updates `state` to the expected
// result and fills `payload` with the JSON to send.
void applyCommand(const LightCommand& command, int segment, const LightConfig& light,
                  WledState& state, JsonDocument& payload);

// Tells which preset a lamp shows. WLED forgets the preset as soon as anything
// changes; with `keep` it stays active until the effect or colors change.
class PresetTracker {
public:
  void reset() { preset = -1; }
  void update(const WledState& state, bool keep);
  int16_t active() const { return preset; }

private:
  int16_t  preset = -1;
  uint32_t lookHash = 0;
};
