/*
 * Matter WiFi WLED Bridge - Sharing Options of a WLED Device Implementation
 */

#include "web_wled_options.h"
#include "wled_http.h"

#include <Arduino.h>

static const int REQUEST_TIMEOUT_MS = 5000;
static const int MAX_PRESET_ID = 250;

static bool readInfo(const char* host, uint16_t port, JsonDocument& out) {
  JsonDocument filter, info;
  for (const char* key : {"name", "mac", "ver"}) filter[key] = true;
  for (const char* key : {"count", "rgbw", "cct"}) filter["leds"][key] = true;
  if (!wledGetJson(host, port, "/json/info", filter, info, REQUEST_TIMEOUT_MS)) return false;

  out["name"] = info["name"] | "WLED";
  out["mac"] = info["mac"] | "";
  out["version"] = info["ver"] | "";
  out["ledCount"] = info["leds"]["count"] | 0;
  bool hasCct = info["leds"]["cct"].as<bool>();  // a number in WLED 0.14 and later
  out["type"] = hasCct ? "RGBCCT" : info["leds"]["rgbw"].as<bool>() ? "RGBW" : "RGB";
  return true;
}

static bool readSegments(const char* host, uint16_t port, JsonDocument& out) {
  JsonDocument filter, state;
  JsonObject wanted = filter["seg"].add<JsonObject>();
  for (const char* key : {"id", "n", "start", "stop"}) wanted[key] = true;
  if (!wledGetJson(host, port, "/json/state", filter, state, REQUEST_TIMEOUT_MS)) return false;

  JsonArray segments = out["segments"].to<JsonArray>();
  int position = 0;
  for (JsonObjectConst item : state["seg"].as<JsonArrayConst>()) {
    JsonObject segment = segments.add<JsonObject>();
    segment["id"] = item["id"] | position;
    segment["name"] = item["n"] | "";
    segment["start"] = item["start"] | 0;
    segment["stop"] = item["stop"] | 0;
    position++;
  }
  return true;
}

// A device without presets may not have this file, so that is no error
static void readPresets(const char* host, uint16_t port, JsonDocument& out) {
  JsonArray presets = out["presets"].to<JsonArray>();
  JsonDocument filter, stored;
  filter["*"]["n"] = true;
  bool ok = wledGetJson(host, port, "/presets.json", filter, stored, REQUEST_TIMEOUT_MS);
  out["presetsRead"] = ok;
  if (!ok) return;

  for (JsonPairConst entry : stored.as<JsonObjectConst>()) {
    int id = atoi(entry.key().c_str());
    if (id < 1 || id > MAX_PRESET_ID) continue;
    JsonObject preset = presets.add<JsonObject>();
    preset["id"] = id;
    preset["name"] = entry.value()["n"] | "";
  }
}

bool readWledOptions(const char* host, uint16_t port, JsonDocument& out) {
  if (!readInfo(host, port, out) || !readSegments(host, port, out)) return false;
  readPresets(host, port, out);
  return true;
}
