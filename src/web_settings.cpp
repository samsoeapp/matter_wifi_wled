/*
 * Matter WiFi WLED Bridge - Settings Page API, Implementation
 */

#include "web_settings.h"
#include "bridge_settings.h"
#include "config_store.h"
#include "firmware_upload.h"
#include "log_buffer.h"
#include "matter_homes.h"
#include "matter_manager.h"
#include "system_metrics.h"
#include "web_request.h"
#include "web_routes.h"
#include "web_state.h"
#include "wifi_manager.h"

#include <WiFi.h>

#ifndef FIRMWARE_VERSION
  #define FIRMWARE_VERSION "0.0.0"
#endif

// Time to send the answer before restarting
static const uint32_t RESTART_DELAY_MS = 1000;

// GET /api/settings - also how the page checks the PIN
static esp_err_t handleSettingsGet(httpd_req_t *req) {
  JsonDocument doc;
  doc["version"] = FIRMWARE_VERSION;
  doc["built"] = __DATE__;
  doc["chip"] = ESP.getChipModel();
  doc["flashSize"] = ESP.getFlashChipSize();
  doc["mac"] = WiFi.macAddress();
  doc["logLevel"] = static_cast<int>(settingsLogLevel());
  doc["defaultPin"] = settingsPinIsDefault();
  doc["network"] = wifiNetworkName();
  doc["ip"] = wifiIpAddress();
  doc["hotspotName"] = HOTSPOT_NAME;
  doc["hotspotPassword"] = HOTSPOT_PASSWORD;
  return sendJson(req, doc);
}

// POST /api/settings {"pin": "1234", "logLevel": 3}, both optional
static esp_err_t handleSettingsPost(httpd_req_t *req) {
  JsonDocument doc;
  if (!readJsonBody(req, doc)) return ESP_OK;
  if (!doc["pin"].isNull() && !saveSettingsPin(doc["pin"] | "")) {
    return sendJsonError(req, 400, "A PIN has 4 to 8 digits");
  }
  if (!doc["logLevel"].isNull() && !saveLogLevel(doc["logLevel"] | -1)) {
    return sendJsonError(req, 400, "Unknown log level");
  }
  return sendOk(req);
}

// GET /api/metrics
static esp_err_t handleMetrics(httpd_req_t *req) {
  JsonDocument doc;
  readSystemMetrics(doc);
  return sendJson(req, doc);
}

// POST /api/wifi
static esp_err_t handleWifiPost(httpd_req_t *req) {
  JsonDocument doc;
  if (!readJsonBody(req, doc)) return ESP_OK;
  const char* error = saveWifiCredentials(doc["ssid"] | "", doc["password"] | "");
  if (error) return sendJsonError(req, 400, error);
  sendOk(req);
  delay(RESTART_DELAY_MS);
  ESP.restart();
  return ESP_OK;
}

// GET /api/pairing
static esp_err_t handlePairingGet(httpd_req_t *req) {
  if (!matterIsStarted()) return sendJsonError(req, 409, "Share a WLED device first");
  JsonDocument doc;
  addPairingCodes(doc.to<JsonObject>());
  return sendJson(req, doc);
}

// POST /api/pairing - let another app pair
static esp_err_t handlePairingPost(httpd_req_t *req) {
  if (!matterIsStarted()) return sendJsonError(req, 409, "Share a WLED device first");
  if (matterHomes().count >= MAX_HOMES) {
    return sendJsonError(req, 409, "The bridge is paired with the maximum number of apps");
  }
  matterOpenPairing();
  return sendOk(req);
}

// POST /api/matter-reset
static esp_err_t handleMatterReset(httpd_req_t *req) {
  sendOk(req);
  delay(RESTART_DELAY_MS);
  matterFactoryReset();  // restarts
  return ESP_OK;
}

// POST /api/factory-reset
static esp_err_t handleFactoryReset(httpd_req_t *req) {
  configStore.factoryReset();
  eraseWifiCredentials();
  eraseBridgeSettings();
  return handleMatterReset(req);
}

// GET /api/logs - recent log lines as plain text
static esp_err_t handleLogs(httpd_req_t *req) {
  httpd_resp_set_type(req, "text/plain; charset=utf-8");

  // Sent in pieces, because there may be no free memory for a copy of it all
  char piece[1024];
  LogRing::Reader reader = logBufferStartReading();
  size_t len = logBufferRead(reader, piece, sizeof(piece));
  if (len == 0) return httpd_resp_send(req, "Nothing logged yet.", HTTPD_RESP_USE_STRLEN);

  while (len > 0) {
    esp_err_t err = httpd_resp_send_chunk(req, piece, static_cast<ssize_t>(len));
    if (err != ESP_OK) return err;
    len = logBufferRead(reader, piece, sizeof(piece));
  }
  return httpd_resp_send_chunk(req, nullptr, 0);
}

// POST /api/logs/clear
static esp_err_t handleLogsClear(httpd_req_t *req) {
  logBufferClear();
  return sendOk(req);
}

static const WebRoute ROUTES[] = {
  {"/api/settings",      HTTP_GET,  handleSettingsGet,    ACCESS_PIN},
  {"/api/settings",      HTTP_POST, handleSettingsPost,   ACCESS_PIN},
  {"/api/metrics",       HTTP_GET,  handleMetrics,        ACCESS_PIN},
  {"/api/wifi",          HTTP_POST, handleWifiPost,       ACCESS_PIN_EXCEPT_SETUP},
  {"/api/pairing",       HTTP_GET,  handlePairingGet,     ACCESS_PIN},
  {"/api/pairing",       HTTP_POST, handlePairingPost,    ACCESS_PIN},
  {"/api/matter-reset",  HTTP_POST, handleMatterReset,    ACCESS_PIN},
  {"/api/factory-reset", HTTP_POST, handleFactoryReset,   ACCESS_PIN},
  {"/api/logs",          HTTP_GET,  handleLogs,           ACCESS_PIN},
  {"/api/logs/clear",    HTTP_POST, handleLogsClear,      ACCESS_PIN},
  {"/api/ota",           HTTP_POST, handleFirmwareUpload, ACCESS_PIN},
};

void registerSettingsRoutes(httpd_handle_t server) {
  registerRoutes(server, ROUTES, sizeof(ROUTES) / sizeof(ROUTES[0]));
}
