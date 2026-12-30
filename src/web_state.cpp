/*
 * Matter WiFi WLED Bridge - State Shown on the Web Page, Implementation
 */

#include "web_state.h"
#include "color_convert.h"
#include "config_store.h"
#include "matter_manager.h"
#include "wifi_manager.h"
#include "wled_output.h"

// ── Status ───────────────────────────────────────────────────────────────────

StatusSnapshot takeStatusSnapshot() {
  StatusSnapshot status;
  memset(&status, 0, sizeof(status));  // also the padding, for statusChanged()
  status.connected     = isWiFiConnected();
  status.setupMode     = wifiInSetupMode();
  status.matterStarted = matterIsStarted();
  status.lightCount    = configStore.getLightCount();
  status.notShared     = matterNotSharedCount();
  status.homes         = matterHomes();
  return status;
}

bool statusChanged(const StatusSnapshot& a, const StatusSnapshot& b) {
  return memcmp(&a, &b, sizeof(StatusSnapshot)) != 0;
}

void addPairingCodes(JsonObject json) {
  char code[13];
  matterGetPairingCode(code, sizeof(code));
  json["pairingCode"] = code;
  char qr[28];
  matterGetQRPayload(qr, sizeof(qr));
  json["qrPayload"] = qr;
}

static const char* describeMatter(const StatusSnapshot& status) {
  if (status.matterStarted) return "Running";
  if (status.lightCount == 0) return "Disabled - no lights configured";
  return status.connected ? "Disabled - nothing shared yet" : "Waiting for WiFi...";
}

static void addHomes(JsonArray json, const MatterHomes& homes) {
  for (uint8_t i = 0; i < homes.count; i++) {
    JsonObject home = json.add<JsonObject>();
    home["app"] = homeAppName(homes.homes[i].vendorId);
    home["label"] = homes.homes[i].label;
    home["connected"] = homes.homes[i].connected;
    home["staysConnected"] = homeAppStaysConnected(homes.homes[i].vendorId);
  }
}

String buildStatusJson() {
  StatusSnapshot status = takeStatusSnapshot();
  JsonDocument doc;
  doc["wifi"] = status.connected ? wifiNetworkName() : String("Not connected");
  if (status.connected) doc["ip"] = wifiIpAddress();
  doc["apMode"] = status.setupMode;
  doc["matter"] = describeMatter(status);
  doc["matterRunning"] = status.matterStarted;
  doc["lightCount"] = status.lightCount;
  doc["notShared"] = status.notShared;
  doc["pairingOpen"] = status.homes.pairingOpen;
  addHomes(doc["homes"].to<JsonArray>(), status.homes);
  // Once paired, the codes are only shown in the settings
  if (status.matterStarted && status.homes.count == 0) addPairingCodes(doc.as<JsonObject>());
  doc["freeHeap"] = esp_get_free_heap_size();
  doc["minFreeHeap"] = esp_get_minimum_free_heap_size();

  String json;
  serializeJson(doc, json);
  return json;
}

// ── Lights ───────────────────────────────────────────────────────────────────

// What a WLED device shows right now, as RGBW with the brightness applied.
// Zeroed while its state is unknown.
static LightSnapshot takeLampSnapshot(uint8_t light) {
  LightSnapshot snapshot = {};
  snapshot.reachable = wledOutput.isReachable(light);
  LightView view;
  if (!wledOutput.getLampView(light, view)) return snapshot;

  snapshot.known = true;
  snapshot.powerOn = view.on;
  if (!view.on) return snapshot;
  if (view.mirek != 0) {
    mirekToRGB(view.mirek, view.color.r, view.color.g, view.color.b);
    view.color.w = 0;
  }
  snapshot.brightness = view.level;
  snapshot.r = view.color.r * view.level / 254;
  snapshot.g = view.color.g * view.level / 254;
  snapshot.b = view.color.b * view.level / 254;
  snapshot.w = view.color.w * view.level / 254;
  return snapshot;
}

// Build a lightstate SSE data payload (same fields as GET /api/lights/state)
String buildLightStateJson() {
  JsonDocument doc;
  JsonArray arr = doc["lights"].to<JsonArray>();
  uint8_t count = configStore.getLightCount();
  for (uint8_t i = 0; i < count; i++) {
    LightSnapshot lamp = takeLampSnapshot(i);
    uint16_t x, y;
    rgbToXY(min(255, lamp.r + lamp.w), min(255, lamp.g + lamp.w), min(255, lamp.b + lamp.w), x, y);
    JsonObject obj = arr.add<JsonObject>();
    obj["known"] = lamp.known;
    obj["reachable"] = lamp.reachable;
    obj["on"] = lamp.powerOn;
    obj["bri"] = lamp.brightness;
    obj["r"] = lamp.r;
    obj["g"] = lamp.g;
    obj["b"] = lamp.b;
    obj["w"] = lamp.w;
    obj["x"] = serialized(String(x / 65279.0f, 4));
    obj["y"] = serialized(String(y / 65279.0f, 4));
  }
  String json;
  serializeJson(doc, json);
  return json;
}

void takeLightSnapshot(LightSnapshot* out, uint8_t count) {
  for (uint8_t i = 0; i < count; i++) out[i] = takeLampSnapshot(i);
}

bool lightsChanged(const LightSnapshot* a, const LightSnapshot* b, uint8_t count) {
  return memcmp(a, b, count * sizeof(LightSnapshot)) != 0;
}
