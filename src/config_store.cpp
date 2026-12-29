/*
 * Matter WiFi WLED Bridge - Configuration Storage Implementation
 */

#include "config_store.h"

#include <nvs.h>

ConfigStore configStore;

static const char* CONFIG_NS = "mtwled";

// Written by firmware up to 0.1.0: MAC address without colons -> endpoint ID
static const char* LEGACY_ENDPOINT_NS = "mtwled_epmap";

// Bits of the stored options of a light
static const uint8_t OPTION_SHARE_LAMP   = 1 << 0;
static const uint8_t OPTION_KEEP_EFFECT  = 1 << 1;
static const uint8_t OPTION_INSTANT_ON   = 1 << 2;
static const uint8_t OPTION_LIVE_UPDATES = 1 << 3;
static const uint8_t OPTION_KEEP_PRESET  = 1 << 4;

struct LightKey {
  char text[16];
  LightKey(uint8_t index, const char* field) {
    snprintf(text, sizeof(text), "l%u_%s", index, field);
  }
};

static uint8_t packOptions(const LightConfig& light) {
  return (light.shareLamp   ? OPTION_SHARE_LAMP   : 0) |
         (light.keepEffect  ? OPTION_KEEP_EFFECT  : 0) |
         (light.instantOn   ? OPTION_INSTANT_ON   : 0) |
         (light.liveUpdates ? OPTION_LIVE_UPDATES : 0) |
         (light.keepPreset  ? OPTION_KEEP_PRESET  : 0);
}

static void unpackOptions(uint8_t options, LightConfig& light) {
  light.shareLamp   = options & OPTION_SHARE_LAMP;
  light.keepEffect  = options & OPTION_KEEP_EFFECT;
  light.instantOn   = options & OPTION_INSTANT_ON;
  light.liveUpdates = options & OPTION_LIVE_UPDATES;
  light.keepPreset  = options & OPTION_KEEP_PRESET;
}

static uint16_t legacyEndpointOf(const char* mac) {
  char key[13] = {};
  uint8_t length = 0;
  for (const char* c = mac; *c != '\0' && length < 12; c++) {
    if (*c != ':') key[length++] = *c;
  }
  if (length == 0) return 0;

  nvs_handle_t handle;
  if (nvs_open(LEGACY_ENDPOINT_NS, NVS_READONLY, &handle) != ESP_OK) return 0;
  uint16_t endpoint = 0;
  nvs_get_u16(handle, key, &endpoint);
  nvs_close(handle);
  return endpoint;
}

// ── Lights ───────────────────────────────────────────────────────────────────

static void saveLight(Preferences& prefs, uint8_t i, const LightConfig& light) {
  prefs.putString(LightKey(i, "name").text, light.name);
  prefs.putUChar(LightKey(i, "type").text, static_cast<uint8_t>(light.type));
  prefs.putString(LightKey(i, "host").text, light.wledHost);
  prefs.putUShort(LightKey(i, "port").text, light.wledPort);
  prefs.putString(LightKey(i, "mac").text, light.mac);
  prefs.putUShort(LightKey(i, "ep").text, light.endpointId);
  prefs.putUChar(LightKey(i, "opts").text, packOptions(light));
}

static void loadLight(Preferences& prefs, uint8_t i, LightConfig& light) {
  strlcpy(light.name, prefs.getString(LightKey(i, "name").text, "Light").c_str(),
          sizeof(light.name));
  light.type = static_cast<LightType>(prefs.getUChar(LightKey(i, "type").text, LIGHT_TYPE_RGB));
  strlcpy(light.wledHost, prefs.getString(LightKey(i, "host").text, "").c_str(),
          sizeof(light.wledHost));
  light.wledPort = prefs.getUShort(LightKey(i, "port").text, 80);
  strlcpy(light.mac, prefs.getString(LightKey(i, "mac").text, "").c_str(), sizeof(light.mac));
  light.endpointId = prefs.getUShort(LightKey(i, "ep").text, 0);
  setDefaultOptions(light);
  unpackOptions(prefs.getUChar(LightKey(i, "opts").text, packOptions(light)), light);
}

// ── Segments and presets ─────────────────────────────────────────────────────

static void saveParts(Preferences& prefs, const BridgeConfig& config) {
  JsonDocument doc;
  JsonArray list = doc.to<JsonArray>();
  for (uint8_t i = 0; i < config.partCount; i++) {
    const SharedPart& part = config.parts[i];
    JsonObject item = list.add<JsonObject>();
    item["k"] = static_cast<uint8_t>(part.kind);
    item["l"] = part.light;
    item["id"] = part.wledId;
    item["ep"] = part.endpointId;
    item["n"] = part.name;
  }
  String json;
  serializeJson(doc, json);
  prefs.putString("parts", json);
}

static void loadParts(Preferences& prefs, BridgeConfig& config) {
  JsonDocument doc;
  if (deserializeJson(doc, prefs.getString("parts", "[]"))) {
    ESP_LOGE("Config", "Stored segments and presets are unreadable");
    return;
  }
  for (JsonObjectConst item : doc.as<JsonArrayConst>()) {
    if (config.partCount >= MAX_SHARED_PARTS) break;
    SharedPart& part = config.parts[config.partCount];
    part.kind = (item["k"] | 0) == PART_PRESET ? PART_PRESET : PART_SEGMENT;
    part.light = item["l"] | 0;
    part.wledId = item["id"] | 0;
    part.endpointId = item["ep"] | 0;
    strlcpy(part.name, item["n"] | "", sizeof(part.name));
    if (part.light < config.lightCount && part.endpointId != 0) config.partCount++;
  }
}

// ── ConfigStore ──────────────────────────────────────────────────────────────

void ConfigStore::begin() {
  mutex = xSemaphoreCreateMutex();
  load();
}

void ConfigStore::load() {
  config = {};
  Preferences prefs;
  // Open in read-write mode to ensure namespace is created on first boot
  if (!prefs.begin(CONFIG_NS, false)) {
    ESP_LOGW("Config", "NVS namespace init failed, starting with empty config");
    config.nextEndpointId = FIRST_ENDPOINT_ID;
    return;
  }

  config.lightCount = min<uint8_t>(prefs.getUChar("lightCount", 0), MAX_LIGHTS);
  for (uint8_t i = 0; i < config.lightCount; i++) loadLight(prefs, i, config.lights[i]);
  loadParts(prefs, config);
  config.nextEndpointId = prefs.getUShort("nextEp", 0);
  prefs.end();

  if (config.nextEndpointId == 0) {
    uint16_t fromMac[MAX_LIGHTS] = {};
    for (uint8_t i = 0; i < config.lightCount; i++) {
      fromMac[i] = legacyEndpointOf(config.lights[i].mac);
    }
    adoptLegacyEndpoints(config, fromMac);
    save();
  }
  ESP_LOGI("Config", "Loaded %u WLED devices, %u segments and presets", config.lightCount,
           config.partCount);
}

void ConfigStore::save() {
  Preferences prefs;
  if (!prefs.begin(CONFIG_NS, false)) {
    ESP_LOGE("Config", "Can't open NVS, configuration not saved");
    return;
  }
  for (uint8_t i = 0; i < config.lightCount; i++) saveLight(prefs, i, config.lights[i]);
  prefs.putUChar("lightCount", config.lightCount);
  saveParts(prefs, config);
  prefs.putUShort("nextEp", config.nextEndpointId);
  prefs.end();
}

void ConfigStore::copyTo(BridgeConfig& out) {
  xSemaphoreTake(mutex, portMAX_DELAY);
  out = config;
  xSemaphoreGive(mutex);
}

void ConfigStore::toJson(JsonDocument& doc) {
  xSemaphoreTake(mutex, portMAX_DELAY);
  writeConfig(config, doc);
  xSemaphoreGive(mutex);
}

const char* ConfigStore::replaceFromJson(JsonVariantConst json) {
  static BridgeConfig parsed;  // too large for the stack of the web server
  xSemaphoreTake(mutex, portMAX_DELAY);
  const char* error = parseConfig(json, config, parsed);
  if (!error) {
    config = parsed;
    save();
    revision = revision + 1;
  }
  xSemaphoreGive(mutex);
  return error;
}

void ConfigStore::factoryReset() {
  xSemaphoreTake(mutex, portMAX_DELAY);
  Preferences prefs;
  prefs.begin(CONFIG_NS, false);
  prefs.clear();
  prefs.end();
  config = {};
  config.nextEndpointId = FIRST_ENDPOINT_ID;
  revision = revision + 1;
  xSemaphoreGive(mutex);
  ESP_LOGI("Config", "Factory reset complete");
}
