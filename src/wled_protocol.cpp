/*
 * Matter WiFi WLED Bridge - WLED JSON Protocol Implementation
 */

#include "wled_protocol.h"
#include "color_convert.h"

#include <algorithm>
#include <string.h>

static const uint8_t EFFECT_SOLID = 0;

// WLED stores a color temperature as (kelvin - 1900) / 32
static const uint16_t CCT_BASE_KELVIN = 1900;
static const uint16_t CCT_STEP_KELVIN = 32;

// ── Unit conversions ─────────────────────────────────────────────────────────

static uint8_t levelToWled(uint8_t level) {
  return level >= 254 ? 255 : level + 1;
}

static uint8_t levelFromWled(uint8_t bri) {
  if (bri >= 255) return 254;
  return bri <= 2 ? 1 : bri - 1;
}

static uint8_t mirekToCct(uint16_t mirek) {
  int kelvin = 1000000 / std::max<uint16_t>(mirek, 1);
  return std::clamp((kelvin - CCT_BASE_KELVIN) / CCT_STEP_KELVIN, 0, 255);
}

static uint16_t cctToMirek(uint8_t cct) {
  int kelvin = CCT_BASE_KELVIN + cct * CCT_STEP_KELVIN;
  return std::clamp<int>(1000000 / kelvin, MIREK_COOLEST, MIREK_WARMEST);
}

// ── Reading the state ────────────────────────────────────────────────────────

void buildStateFilter(JsonDocument& filter) {
  for (const char* key : {"on", "bri", "ps", "pl"}) filter[key] = true;
  JsonObject segment = filter["seg"].add<JsonObject>();
  for (const char* key : {"id", "on", "bri", "cct", "col", "fx", "pal", "sx", "ix"}) {
    segment[key] = true;
  }
}

static void hashValue(uint32_t& hash, uint32_t value) {
  for (uint8_t i = 0; i < 4; i++) {
    hash = (hash ^ ((value >> (8 * i)) & 0xFF)) * 16777619u;  // FNV-1a
  }
}

static void hashLook(uint32_t& hash, JsonObjectConst segment) {
  for (const char* key : {"id", "fx", "pal", "sx", "ix", "cct"}) {
    hashValue(hash, segment[key] | 0);
  }
  for (JsonArrayConst color : segment["col"].as<JsonArrayConst>()) {
    for (JsonVariantConst channel : color) hashValue(hash, channel | 0);
  }
}

bool readWledState(JsonVariantConst json, WledState& state) {
  if (!json["on"].is<bool>() || !json["bri"].is<int>()) return false;

  state = {};
  state.on = json["on"];
  state.bri = json["bri"];
  state.preset = json["ps"] | -1;
  state.playlist = json["pl"] | -1;
  state.lookHash = 2166136261u;

  uint8_t position = 0;
  for (JsonObjectConst item : json["seg"].as<JsonArrayConst>()) {
    if (state.segmentCount >= MAX_WLED_SEGMENTS) break;
    WledSegment& segment = state.segments[state.segmentCount++];
    segment.id = item["id"] | position;
    segment.on = item["on"] | true;
    segment.bri = item["bri"] | 255;
    segment.cct = item["cct"] | 127;
    JsonArrayConst color = item["col"][0];
    segment.color = {color[0] | uint8_t(0), color[1] | uint8_t(0), color[2] | uint8_t(0),
                     color[3] | uint8_t(0)};
    hashLook(state.lookHash, item);
    position++;
  }
  return true;
}

// ── Views ────────────────────────────────────────────────────────────────────

static int findSegment(const WledState& state, int id) {
  for (uint8_t i = 0; i < state.segmentCount; i++) {
    if (state.segments[i].id == id) return i;
  }
  return -1;
}

static int firstLitSegment(const WledState& state) {
  for (uint8_t i = 0; i < state.segmentCount; i++) {
    if (state.segments[i].on) return i;
  }
  return -1;
}

static void viewColor(const WledSegment& segment, LightType type, LightView& view) {
  view.color = segment.color;
  bool onlyWhite = segment.color.w > 0 && !segment.color.r && !segment.color.g && !segment.color.b;
  if (type == LIGHT_TYPE_RGB) view.color.w = 0;
  if (type == LIGHT_TYPE_RGBCCT && onlyWhite) view.mirek = cctToMirek(segment.cct);
}

bool viewLight(const WledState& state, int segment, LightType type, LightView& view) {
  view = {};
  if (segment != WHOLE_LAMP) {
    int index = findSegment(state, segment);
    if (index < 0) return false;
    const WledSegment& shown = state.segments[index];
    view.on = state.on && shown.on;
    view.level = levelFromWled(shown.bri);
    viewColor(shown, type, view);
    return true;
  }

  // A lamp of which every segment is off is dark, whatever its main switch says
  int lit = firstLitSegment(state);
  view.on = state.on && (state.segmentCount == 0 || lit >= 0);
  view.level = levelFromWled(state.bri);
  if (state.segmentCount > 0) viewColor(state.segments[std::max(lit, 0)], type, view);
  return true;
}

// ── Commands ─────────────────────────────────────────────────────────────────

void mergeCommand(LightCommand& pending, const LightCommand& next) {
  LightCommand merged = next;
  if (next.on && !next.setLevel && pending.setLevel) {
    merged.setLevel = true;
    merged.level = pending.level;
  }
  if (next.colorChange == COLOR_UNCHANGED) {
    merged.colorChange = pending.colorChange;
    merged.r = pending.r;
    merged.g = pending.g;
    merged.b = pending.b;
    merged.mirek = pending.mirek;
  }
  pending = merged;
}

// Let the white LEDs do the part all three colors have in common
static void moveToWhite(WledColor& color) {
  color.w = std::min({color.r, color.g, color.b});
  color.r -= color.w;
  color.g -= color.w;
  color.b -= color.w;
}

static void applyColor(const LightCommand& command, const LightConfig& light,
                       WledSegment& segment, JsonObject json) {
  if (command.colorChange == COLOR_UNCHANGED) return;

  WledColor color = {command.r, command.g, command.b, 0};
  if (command.colorChange == COLOR_TEMPERATURE && light.type == LIGHT_TYPE_RGBCCT) {
    color = {0, 0, 0, 255};
    segment.cct = mirekToCct(command.mirek);
    json["cct"] = segment.cct;
  } else {
    if (command.colorChange == COLOR_TEMPERATURE) {
      mirekToRGB(command.mirek, color.r, color.g, color.b);
    }
    if (light.type != LIGHT_TYPE_RGB) moveToWhite(color);
  }
  segment.color = color;

  JsonArray channels = json["col"].to<JsonArray>().add<JsonArray>();
  channels.add(color.r);
  channels.add(color.g);
  channels.add(color.b);
  if (light.type != LIGHT_TYPE_RGB) channels.add(color.w);
  if (!light.keepEffect) json["fx"] = EFFECT_SOLID;
}

static void setSegmentPower(WledSegment& segment, bool on, JsonObject json) {
  segment.on = on;
  json["on"] = on;
}

static JsonObject addSegment(JsonArray list, const WledSegment& segment) {
  JsonObject json = list.add<JsonObject>();
  json["id"] = segment.id;
  return json;
}

static void commandLamp(const LightCommand& command, const LightConfig& light, WledState& state,
                        JsonDocument& payload) {
  state.on = command.on;
  payload["on"] = command.on;
  if (command.on && command.setLevel) {
    state.bri = levelToWled(command.level);
    payload["bri"] = state.bri;
  }

  if (state.segmentCount == 0) return;
  bool wakeSegments = command.on && firstLitSegment(state) < 0;
  if (!wakeSegments && command.colorChange == COLOR_UNCHANGED) return;
  JsonArray list = payload["seg"].to<JsonArray>();
  for (uint8_t i = 0; i < state.segmentCount; i++) {
    JsonObject json = addSegment(list, state.segments[i]);
    if (wakeSegments) setSegmentPower(state.segments[i], true, json);
    applyColor(command, light, state.segments[i], json);
  }
}

static void commandSegment(const LightCommand& command, uint8_t index, const LightConfig& light,
                           WledState& state, JsonDocument& payload) {
  JsonArray list = payload["seg"].to<JsonArray>();

  // Turning on one segment of a lamp that is off means turning on the lamp.
  // Its other segments have to stay dark.
  if (command.on && !state.on) {
    for (uint8_t i = 0; i < state.segmentCount; i++) {
      if (i != index && state.segments[i].on) {
        setSegmentPower(state.segments[i], false, addSegment(list, state.segments[i]));
      }
    }
    state.on = true;
    payload["on"] = true;
  }

  WledSegment& segment = state.segments[index];
  JsonObject json = addSegment(list, segment);
  if (command.on && command.setLevel) {
    segment.bri = levelToWled(command.level);
    json["bri"] = segment.bri;
  }
  setSegmentPower(segment, command.on, json);
  applyColor(command, light, segment, json);
}

void applyCommand(const LightCommand& command, int segment, const LightConfig& light,
                  WledState& state, JsonDocument& payload) {
  if (segment == WHOLE_LAMP) {
    commandLamp(command, light, state, payload);
    return;
  }
  int index = findSegment(state, segment);
  if (index >= 0) commandSegment(command, index, light, state, payload);
}

// ── Presets ──────────────────────────────────────────────────────────────────

void PresetTracker::update(const WledState& state, bool keep) {
  if (state.preset > 0) {
    preset = state.preset;
    lookHash = state.lookHash;
  } else if (!keep || state.lookHash != lookHash) {
    preset = -1;
  }
}
