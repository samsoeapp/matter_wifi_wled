/*
 * Matter WiFi WLED Bridge - Configuration Model Implementation
 */

#include "bridge_config.h"

#include <string.h>

static const int MAX_SEGMENT_ID = 31;
static const int MAX_PRESET_ID = 250;

// Copies as much as fits, without cutting a UTF-8 character in half: Matter
// controllers reject such names.
static void copyText(char* out, size_t size, const char* text) {
  size_t length = strlen(text);
  if (length >= size) {
    length = size - 1;
    while (length > 0 && (text[length] & 0xC0) == 0x80) length--;
  }
  memcpy(out, text, length);
  out[length] = '\0';
}

static const char* typeName(LightType type) {
  if (type == LIGHT_TYPE_RGBCCT) return "RGBCCT";
  return type == LIGHT_TYPE_RGBW ? "RGBW" : "RGB";
}

static LightType typeFromName(const char* name) {
  if (strcmp(name, "RGBCCT") == 0) return LIGHT_TYPE_RGBCCT;
  return strcmp(name, "RGBW") == 0 ? LIGHT_TYPE_RGBW : LIGHT_TYPE_RGB;
}

void setDefaultOptions(LightConfig& light) {
  light.shareLamp   = true;
  light.keepEffect  = false;
  light.instantOn   = true;
  light.liveUpdates = true;
  light.keepPreset  = true;
}

uint8_t countSharedLights(const BridgeConfig& config) {
  uint8_t count = 0;
  for (uint8_t i = 0; i < config.lightCount; i++) {
    if (config.lights[i].shareLamp) count++;
  }
  for (uint8_t i = 0; i < config.partCount; i++) {
    if (config.parts[i].kind == PART_SEGMENT) count++;
  }
  return count;
}

static bool endpointInUse(const BridgeConfig& config, uint16_t id) {
  for (uint8_t i = 0; i < config.lightCount; i++) {
    if (config.lights[i].endpointId == id) return true;
  }
  for (uint8_t i = 0; i < config.partCount; i++) {
    if (config.parts[i].endpointId == id) return true;
  }
  return false;
}

// ── Reading ──────────────────────────────────────────────────────────────────

// The endpoint a lamp had before, found by the ID the page sends back or by MAC
static uint16_t previousLampEndpoint(const BridgeConfig& previous, const LightConfig& light,
                                     uint16_t hint) {
  for (uint8_t i = 0; i < previous.lightCount; i++) {
    if (hint != 0 && previous.lights[i].endpointId == hint) return hint;
  }
  for (uint8_t i = 0; i < previous.lightCount; i++) {
    if (light.mac[0] != '\0' && strcmp(previous.lights[i].mac, light.mac) == 0) {
      return previous.lights[i].endpointId;
    }
  }
  return 0;
}

static bool wasPartEndpoint(const BridgeConfig& previous, PartKind kind, uint16_t id) {
  for (uint8_t i = 0; i < previous.partCount; i++) {
    if (previous.parts[i].kind == kind && previous.parts[i].endpointId == id) return true;
  }
  return false;
}

static bool hasPart(const BridgeConfig& config, PartKind kind, uint8_t light, uint8_t wledId) {
  for (uint8_t i = 0; i < config.partCount; i++) {
    const SharedPart& part = config.parts[i];
    if (part.kind == kind && part.light == light && part.wledId == wledId) return true;
  }
  return false;
}

static uint8_t countParts(const BridgeConfig& config, PartKind kind) {
  uint8_t count = 0;
  for (uint8_t i = 0; i < config.partCount; i++) {
    if (config.parts[i].kind == kind) count++;
  }
  return count;
}

static const char* parseParts(JsonArrayConst list, PartKind kind, uint8_t light,
                              const BridgeConfig& previous, BridgeConfig& out) {
  bool isPreset = kind == PART_PRESET;
  for (JsonObjectConst item : list) {
    int id = item["id"] | -1;
    if (id < (isPreset ? 1 : 0) || id > (isPreset ? MAX_PRESET_ID : MAX_SEGMENT_ID)) {
      return isPreset ? "Unknown preset number" : "Unknown segment number";
    }
    if (hasPart(out, kind, light, id)) continue;
    if (countParts(out, kind) >= (isPreset ? MAX_PRESETS : MAX_SHARED_LIGHTS)) {
      return isPreset ? "Too many presets selected" : "Too many lamps and segments selected";
    }

    SharedPart& part = out.parts[out.partCount];
    part.kind = kind;
    part.light = light;
    part.wledId = static_cast<uint8_t>(id);
    copyText(part.name, sizeof(part.name), item["name"] | (isPreset ? "Preset" : "Segment"));

    uint16_t hint = item["ep"] | 0;
    bool known = wasPartEndpoint(previous, kind, hint) && !endpointInUse(out, hint);
    part.endpointId = known ? hint : out.nextEndpointId++;
    out.partCount++;
  }
  return nullptr;
}

static void parseOptions(JsonObjectConst json, LightConfig& light) {
  setDefaultOptions(light);
  light.shareLamp   = json["shareLamp"]   | light.shareLamp;
  light.keepEffect  = json["keepEffect"]  | light.keepEffect;
  light.instantOn   = json["instantOn"]   | light.instantOn;
  light.liveUpdates = json["liveUpdates"] | light.liveUpdates;
  light.keepPreset  = json["keepPreset"]  | light.keepPreset;
}

static const char* parseLight(JsonObjectConst json, const BridgeConfig& previous,
                              BridgeConfig& out) {
  uint8_t index = out.lightCount;
  LightConfig& light = out.lights[index];

  copyText(light.name, sizeof(light.name), json["name"] | "Light");
  copyText(light.wledHost, sizeof(light.wledHost), json["wledHost"] | "");
  copyText(light.mac, sizeof(light.mac), json["mac"] | "");
  light.type = typeFromName(json["type"] | "RGB");
  light.wledPort = json["wledPort"] | 80;
  if (light.wledHost[0] == '\0') return "A WLED device needs an IP address or hostname";
  if (light.wledPort == 0) return "Invalid port number";
  parseOptions(json, light);

  uint16_t endpoint = previousLampEndpoint(previous, light, json["ep"] | 0);
  light.endpointId = endpointInUse(out, endpoint) ? 0 : endpoint;
  if (light.shareLamp && light.endpointId == 0) light.endpointId = out.nextEndpointId++;
  out.lightCount++;

  const char* error = parseParts(json["segments"], PART_SEGMENT, index, previous, out);
  return error ? error : parseParts(json["presets"], PART_PRESET, index, previous, out);
}

const char* parseConfig(JsonVariantConst json, const BridgeConfig& previous, BridgeConfig& out) {
  JsonArrayConst list = json["lights"].as<JsonArrayConst>();
  if (list.isNull()) return "The 'lights' list is missing";
  if (list.size() > MAX_LIGHTS) return "Too many WLED devices";

  memset(&out, 0, sizeof(out));
  out.nextEndpointId = previous.nextEndpointId < FIRST_ENDPOINT_ID ? FIRST_ENDPOINT_ID
                                                                   : previous.nextEndpointId;
  for (JsonObjectConst light : list) {
    const char* error = parseLight(light, previous, out);
    if (error) return error;
  }
  if (countSharedLights(out) > MAX_SHARED_LIGHTS) return "Too many lamps and segments selected";
  return nullptr;
}

// ── Writing ──────────────────────────────────────────────────────────────────

void writeConfig(const BridgeConfig& config, JsonDocument& doc) {
  doc["maxLights"] = MAX_LIGHTS;
  doc["maxSharedLights"] = MAX_SHARED_LIGHTS;
  doc["maxPresets"] = MAX_PRESETS;

  JsonArray list = doc["lights"].to<JsonArray>();
  for (uint8_t i = 0; i < config.lightCount; i++) {
    const LightConfig& light = config.lights[i];
    JsonObject json = list.add<JsonObject>();
    json["name"] = light.name;
    json["type"] = typeName(light.type);
    json["wledHost"] = light.wledHost;
    json["wledPort"] = light.wledPort;
    json["mac"] = light.mac;
    json["ep"] = light.endpointId;
    json["shareLamp"] = light.shareLamp;
    json["keepEffect"] = light.keepEffect;
    json["instantOn"] = light.instantOn;
    json["liveUpdates"] = light.liveUpdates;
    json["keepPreset"] = light.keepPreset;

    JsonArray segments = json["segments"].to<JsonArray>();
    JsonArray presets = json["presets"].to<JsonArray>();
    for (uint8_t k = 0; k < config.partCount; k++) {
      const SharedPart& part = config.parts[k];
      if (part.light != i) continue;
      JsonObject item = (part.kind == PART_PRESET ? presets : segments).add<JsonObject>();
      item["id"] = part.wledId;
      item["name"] = part.name;
      item["ep"] = part.endpointId;
    }
  }
}

// ── Upgrading ────────────────────────────────────────────────────────────────

void adoptLegacyEndpoints(BridgeConfig& config, const uint16_t* fromMac) {
  if (config.nextEndpointId < FIRST_ENDPOINT_ID) config.nextEndpointId = FIRST_ENDPOINT_ID;

  for (uint8_t i = 0; i < config.lightCount; i++) {
    LightConfig& light = config.lights[i];
    if (light.endpointId == 0 && fromMac[i] != 0 && !endpointInUse(config, fromMac[i])) {
      light.endpointId = fromMac[i];
    }
  }

  // Without a stored MAC the old firmware numbered the lamps in order, after
  // the root (0) and the aggregator (1).
  for (uint8_t i = 0; i < config.lightCount; i++) {
    LightConfig& light = config.lights[i];
    if (light.endpointId != 0) continue;
    uint16_t byPosition = 2 + i;
    light.endpointId = endpointInUse(config, byPosition) ? config.nextEndpointId++ : byPosition;
  }
}
