/*
 * Matter WiFi WLED Bridge - WLED Output Implementation
 *
 * Sends HTTP POST requests to WLED devices' /json/state endpoint
 * to control color, brightness, and power state, and polls that endpoint to
 * pick up changes made outside Matter.
 *
 * Uses ESP-IDF's esp_http_client (native, no Arduino SSL dependency).
 */

#include "wled_output.h"
#include "web_ui.h"
#include "matter_manager.h"
#include "http_json_reader.h"
#include <WiFi.h>
#include <ArduinoJson.h>
#include <esp_http_client.h>

WledOutput wledOutput;

// HTTP timeout in ms. Requests block the main loop, so an offline device must
// not hold up the others for long.
static const int HTTP_TIMEOUT_MS = 2000;

static const uint32_t SEND_RETRY_MS = 1000;
static const uint32_t MAX_SEND_ATTEMPTS = 5;

// Switching a preset off turns the light off, unless the same scene also
// controls the light itself
static const uint32_t PRESET_OFF_IGNORE_MS = 2000;

static const uint32_t POLL_INTERVAL_MS = 1500;
static const uint32_t POLL_AFTER_SEND_MS = 1000;
static const uint32_t POLL_OFFLINE_MS = 15000;
static const uint32_t POLL_ERRORS_OFFLINE = 3;

void WledOutput::begin() {
  if (initialized) return;

  for (uint8_t i = 0; i < MAX_LIGHTS; i++) {
    devices[i] = {};
    devices[i].activePreset = -1;
    devices[i].activePlaylist = -1;
    devices[i].forceReport = true;  // start by adopting the real WLED state
  }

  initialized = true;
  ESP_LOGI("WLED", "WLED output initialized");
}

bool WledOutput::postToWled(const LightConfig& cfg, const char* payload, size_t length) {
  if (!isWiFiConnected()) return false;
  if (cfg.wledHost[0] == '\0') return false;

  // Build the URL
  char url[128];
  if (cfg.wledPort != 80) {
    snprintf(url, sizeof(url), "http://%s:%u/json/state", cfg.wledHost, cfg.wledPort);
  } else {
    snprintf(url, sizeof(url), "http://%s/json/state", cfg.wledHost);
  }

  // Send HTTP POST using esp_http_client
  esp_http_client_config_t config = {};
  config.url = url;
  config.method = HTTP_METHOD_POST;
  config.timeout_ms = HTTP_TIMEOUT_MS;

  esp_http_client_handle_t client = esp_http_client_init(&config);
  if (!client) {
    ESP_LOGW("WLED", "HTTP client init failed for %s", cfg.wledHost);
    return false;
  }

  esp_http_client_set_header(client, "Content-Type", "application/json");
  esp_http_client_set_post_field(client, payload, length);

  esp_err_t err = esp_http_client_perform(client);
  int status = esp_http_client_get_status_code(client);
  esp_http_client_cleanup(client);

  if (err != ESP_OK) {
    ESP_LOGW("WLED", "HTTP POST to %s failed: %s", cfg.wledHost, esp_err_to_name(err));
    return false;
  }

  if (status == 200) {
    return true;
  } else {
    ESP_LOGW("WLED", "HTTP POST to %s returned %d", cfg.wledHost, status);
    return false;
  }
}

bool WledOutput::sendToWled(const LightConfig& cfg, const LightState& state, bool withColor) {
  // Build JSON payload
  JsonDocument doc;

  if (!state.powerOn) {
    // Just turn off
    doc["on"] = false;
  } else {
    doc["on"] = true;

    // Map brightness (0-254) to WLED brightness (0-255)
    uint8_t wledBri = (state.brightness >= 254) ? 255
                    : static_cast<uint8_t>(state.brightness + (state.brightness > 0 ? 1 : 0));
    doc["bri"] = wledBri;

    if (withColor) {
      // Build segment with solid effect and color
      JsonArray seg = doc["seg"].to<JsonArray>();
      JsonObject seg0 = seg.add<JsonObject>();
      seg0["fx"] = 0;  // Solid effect

      JsonArray col = seg0["col"].to<JsonArray>();
      JsonArray color0 = col.add<JsonArray>();
      color0.add(state.red);
      color0.add(state.green);
      color0.add(state.blue);

      // Add white channel for RGBW fixtures
      if (cfg.type == LIGHT_TYPE_RGBW) {
        color0.add(state.white);
      }
    }
  }

  // Serialize
  char payload[256];
  size_t payloadLen = serializeJson(doc, payload, sizeof(payload));

  return postToWled(cfg, payload, payloadLen);
}

bool WledOutput::readFromWled(const LightConfig& cfg, LightState& state,
                              int& preset, int& playlist) {
  char url[128];
  snprintf(url, sizeof(url), "http://%s:%u/json/state", cfg.wledHost, cfg.wledPort);

  esp_http_client_config_t config = {};
  config.url = url;
  config.method = HTTP_METHOD_GET;
  config.timeout_ms = HTTP_TIMEOUT_MS;
  esp_http_client_handle_t client = esp_http_client_init(&config);
  if (!client) return false;

  JsonDocument filter;
  filter["on"] = true;
  filter["bri"] = true;
  filter["ps"] = true;
  filter["pl"] = true;
  filter["seg"][0]["col"] = true;

  bool ok = false;
  JsonDocument doc;
  if (esp_http_client_open(client, 0) == ESP_OK &&
      esp_http_client_fetch_headers(client) >= 0 &&
      esp_http_client_get_status_code(client) == 200) {
    HttpJsonReader reader(client);
    ok = !deserializeJson(doc, reader, DeserializationOption::Filter(filter));
  }
  esp_http_client_close(client);
  esp_http_client_cleanup(client);
  if (!ok) return false;
  if (!doc["on"].is<bool>() || !doc["bri"].is<int>()) return false;

  state.powerOn = doc["on"].as<bool>();
  preset = doc["ps"] | -1;
  playlist = doc["pl"] | -1;

  // Inverse of the mapping in sendToWled(): 1-255 -> 1-254
  int bri = doc["bri"].as<int>();
  state.brightness = (bri >= 255) ? 254 : (bri <= 2) ? 1 : static_cast<uint8_t>(bri - 1);

  // Primary color of the first segment. Keep the old color if WLED sends none.
  JsonArrayConst col = doc["seg"][0]["col"][0].as<JsonArrayConst>();
  if (col.size() >= 3) {
    state.red   = col[0] | 0;
    state.green = col[1] | 0;
    state.blue  = col[2] | 0;
    state.white = (cfg.type == LIGHT_TYPE_RGBW) ? (col[3] | 0) : 0;
  }
  return true;
}

void WledOutput::update(const LightConfig* lights, const LightState* states, uint8_t count) {
  if (!initialized) return;
  if (!isWiFiConnected()) return;

  for (uint8_t i = 0; i < count; i++) {
    if (!lights[i].active) continue;
    if (lights[i].wledHost[0] == '\0') continue;

    DeviceState& d = devices[i];
    uint32_t seq = matterCommandSeq(i);
    uint32_t colorSeq = matterColorSeq(i);
    if (seq == d.sentSeq) {
      if (!matterHasPending(i)) updatePreset(i, lights[i]);
      continue;
    }
    if (d.sendErrors > 0 && static_cast<int32_t>(millis() - d.nextSendMs) < 0) continue;

    // Only include the color when a color was set. Sending it with a plain
    // on/off or brightness command would replace the running WLED effect.
    if (sendToWled(lights[i], states[i], colorSeq != d.sentColorSeq)) {
      if (d.sendErrors > 0) {
        ESP_LOGI("WLED", "Device %s recovered after %lu errors",
                 lights[i].wledHost, (unsigned long)d.sendErrors);
      }
      d.sendErrors = 0;
      d.sentSeq = seq;
      d.lastCommandMs = millis();
      if (states[i].powerOn) d.sentColorSeq = colorSeq;
      d.forceReport = true;
      d.nextPollMs = millis() + POLL_AFTER_SEND_MS;
    } else {
      d.sendErrors++;
      d.nextSendMs = millis() + SEND_RETRY_MS;
      if (d.sendErrors >= MAX_SEND_ATTEMPTS) {
        // Give up: don't switch a light minutes later when it comes back.
        ESP_LOGW("WLED", "Device %s: command dropped after %lu attempts",
                 lights[i].wledHost, (unsigned long)d.sendErrors);
        d.sendErrors = 0;
        d.sentSeq = seq;
        d.sentColorSeq = colorSeq;
        d.forceReport = true;
      }
    }
  }
}

void WledOutput::updatePreset(uint8_t i, const LightConfig& cfg) {
  DeviceState& d = devices[i];

  uint8_t id;
  bool on;
  if (matterTakePresetCommand(i, id, on)) {
    d.presetErrors = 0;
    d.presetToSend = on ? id : 0;
    bool active = d.activePreset == id || d.activePlaylist == id;
    bool lightCommanded = d.lastCommandMs != 0 &&
                          millis() - d.lastCommandMs < PRESET_OFF_IGNORE_MS;
    d.offToSend = !on && active && !lightCommanded;
    // Nothing to send: let the next poll correct the switches in Matter
    d.nextPollMs = millis();
    d.nextSendMs = millis();
  }

  if (d.presetToSend == 0 && !d.offToSend) return;
  if (d.presetErrors > 0 && static_cast<int32_t>(millis() - d.nextSendMs) < 0) return;

  char payload[40];
  int len = d.presetToSend != 0
      ? snprintf(payload, sizeof(payload), "{\"on\":true,\"ps\":%u}", d.presetToSend)
      : snprintf(payload, sizeof(payload), "{\"on\":false}");

  if (postToWled(cfg, payload, len)) {
    ESP_LOGI("WLED", "Preset sent to %s: %s", cfg.wledHost, payload);
    if (d.presetToSend != 0) d.activePreset = d.presetToSend;
  } else if (++d.presetErrors < MAX_SEND_ATTEMPTS) {
    d.nextSendMs = millis() + SEND_RETRY_MS;
    return;
  } else {
    ESP_LOGW("WLED", "Device %s: preset command dropped", cfg.wledHost);
  }
  d.presetToSend = 0;
  d.offToSend = false;
  d.presetErrors = 0;
  d.nextPollMs = millis() + POLL_AFTER_SEND_MS;
}

void WledOutput::poll(const LightConfig* lights, uint8_t count) {
  if (!initialized || count == 0) return;
  if (!isWiFiConnected() || !matterIsStarted()) return;
  // Lights may have moved to another index than their Matter endpoint
  if (matterRestartNeeded()) return;

  for (uint8_t n = 0; n < count; n++) {
    uint8_t i = (pollIndex + n) % count;
    DeviceState& d = devices[i];

    if (!lights[i].active || lights[i].wledHost[0] == '\0') continue;
    if (static_cast<int32_t>(millis() - d.nextPollMs) < 0) continue;
    // An undelivered command is newer than anything WLED can tell us
    if (matterHasPending(i) || matterCommandSeq(i) != d.sentSeq) continue;
    if (matterPresetPending(i) || d.presetToSend != 0 || d.offToSend) continue;

    pollIndex = (i + 1) % count;

    LightState state = matterGetLightState(i);
    int preset = -1, playlist = -1;
    if (readFromWled(lights[i], state, preset, playlist)) {
      if (d.pollErrors >= POLL_ERRORS_OFFLINE) {
        ESP_LOGI("WLED", "Device %s is reachable again", lights[i].wledHost);
      }
      d.pollErrors = 0;
      d.nextPollMs = millis() + POLL_INTERVAL_MS;
      // matterReportState() ignores this if a command came in meanwhile
      if (!matterHasPending(i)) {
        matterReportState(i, state, d.forceReport);
        matterReportPreset(i, state.powerOn, preset, playlist);
        d.forceReport = false;
        d.activePreset = preset;
        d.activePlaylist = playlist;
      }
    } else {
      d.pollErrors++;
      d.forceReport = true;
      if (d.pollErrors == POLL_ERRORS_OFFLINE) {
        ESP_LOGW("WLED", "Can't read state of %s", lights[i].wledHost);
      }
      d.nextPollMs = millis() + (d.pollErrors >= POLL_ERRORS_OFFLINE ? POLL_OFFLINE_MS
                                                                    : POLL_INTERVAL_MS);
    }
    return;  // one HTTP request per call keeps the loop responsive
  }
}

void WledOutput::stop() {
  if (!initialized) return;

  initialized = false;
  ESP_LOGI("WLED", "WLED output stopped");
}
