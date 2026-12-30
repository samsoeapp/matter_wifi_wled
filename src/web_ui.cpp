/*
 * Matter WiFi WLED Bridge - Web UI Implementation
 *
 * Serves the page itself (from web/) and the REST API for WLED devices and
 * status. The settings are in web_settings.cpp, live updates in web_events.cpp.
 *
 * Uses the ESP-IDF native HTTP server, which runs in its own FreeRTOS task.
 */

#include "web_ui.h"
#include "config_store.h"
#include "usage_reporter.h"
#include "web_assets.h"
#include "web_events.h"
#include "web_request.h"
#include "web_routes.h"
#include "web_settings.h"
#include "web_state.h"
#include "web_wled_options.h"
#include "wifi_manager.h"
#include "wled_discovery.h"

// ── Route handlers ──────────────────────────────────────────────────────────

// GET / — Serve the main page
static esp_err_t handleRoot(httpd_req_t *req) {
  httpd_resp_set_type(req, "text/html");
  httpd_resp_set_hdr(req, "Content-Encoding", "gzip");
  return httpd_resp_send(req, reinterpret_cast<const char*>(WEB_PAGE_GZ), sizeof(WEB_PAGE_GZ));
}

// GET /api/status
static esp_err_t handleStatus(httpd_req_t *req) {
  return sendJson(req, buildStatusJson());
}

// GET /api/lights/state
static esp_err_t handleLightState(httpd_req_t *req) {
  return sendJson(req, buildLightStateJson());
}

// GET /api/wled/discover
static esp_err_t handleWledDiscover(httpd_req_t *req) {
  std::vector<WledDeviceInfo> devices;
  wledDiscover(devices);

  JsonDocument doc;
  JsonArray arr = doc["devices"].to<JsonArray>();
  for (const auto& dev : devices) {
    JsonObject obj = arr.add<JsonObject>();
    obj["name"] = dev.name;
    obj["host"] = dev.host;
    obj["hostname"] = dev.hostname;
    obj["port"] = dev.port;
    obj["mac"] = dev.mac;
    obj["ledCount"] = dev.ledCount;
    obj["isRGBW"] = dev.isRGBW;
    obj["type"] = dev.hasCCT ? "RGBCCT" : dev.isRGBW ? "RGBW" : "RGB";
    obj["version"] = dev.version;
  }
  return sendJson(req, doc);
}

// GET /api/wled/options?host=<host>&port=<port> - what a WLED device can share
static esp_err_t handleWledOptions(httpd_req_t *req) {
  char query[128] = {};
  char host[64] = {};
  char port[8] = "80";
  if (httpd_req_get_url_query_str(req, query, sizeof(query)) != ESP_OK ||
      httpd_query_key_value(query, "host", host, sizeof(host)) != ESP_OK) {
    return sendJsonError(req, 400, "Unknown device");
  }
  httpd_query_key_value(query, "port", port, sizeof(port));

  JsonDocument doc;
  if (!readWledOptions(host, atoi(port), doc)) {
    return sendJsonError(req, 500, "This WLED device doesn't answer");
  }
  return sendJson(req, doc);
}

// GET /api/config
static esp_err_t handleConfigGet(httpd_req_t *req) {
  JsonDocument doc;
  configStore.toJson(doc);
  return sendJson(req, doc);
}

// POST /api/config
static esp_err_t handleConfigPost(httpd_req_t *req) {
  JsonDocument doc;
  if (!readJsonBody(req, doc)) return ESP_OK;

  const char* error = configStore.replaceFromJson(doc.as<JsonVariantConst>());
  if (error) {
    ESP_LOGW("Web", "Config rejected: %s", error);
    return sendJsonError(req, 400, error);
  }
  ESP_LOGI("Web", "Config saved: %d WLED devices", configStore.getLightCount());
  return sendOk(req);
}

// POST /api/restart
static esp_err_t handleRestart(httpd_req_t *req) {
  sendOk(req);
  delay(1000);
  ESP.restart();
  return ESP_OK;
}

// GET /api/usage-info
static esp_err_t handleUsageInfo(httpd_req_t *req) {
  return sendJson(req, usageGetInfoJson());
}

// POST /api/usage-consent
static esp_err_t handleUsageConsent(httpd_req_t *req) {
  JsonDocument doc;
  if (!readJsonBody(req, doc)) return ESP_OK;

  bool consent = doc["consent"] | false;
  bool remember = doc["remember"] | false;
  usageSaveConsent(consent, remember);
  return sendOk(req);
}

// Catch-all handler for captive portal redirect / 404
static esp_err_t handleNotFound(httpd_req_t *req) {
  if (wifiInSetupMode()) {
    httpd_resp_set_status(req, "302 Found");
    httpd_resp_set_hdr(req, "Location", "http://192.168.4.1/");
    return httpd_resp_send(req, "Redirecting to captive portal", HTTPD_RESP_USE_STRLEN);
  }
  httpd_resp_set_status(req, "404 Not Found");
  return httpd_resp_send(req, "Not found", HTTPD_RESP_USE_STRLEN);
}

// ── Public functions ────────────────────────────────────────────────────────

static const WebRoute ROUTES[] = {
  {"/",                  HTTP_GET,  handleRoot,         ACCESS_OPEN},
  {"/api/status",        HTTP_GET,  handleStatus,       ACCESS_OPEN},
  {"/api/lights/state",  HTTP_GET,  handleLightState,   ACCESS_OPEN},
  {"/api/events",        HTTP_GET,  handleEvents,       ACCESS_OPEN},
  {"/api/wled/discover", HTTP_GET,  handleWledDiscover, ACCESS_OPEN},
  {"/api/wled/options",  HTTP_GET,  handleWledOptions,  ACCESS_OPEN},
  {"/api/config",        HTTP_GET,  handleConfigGet,    ACCESS_OPEN},
  {"/api/config",        HTTP_POST, handleConfigPost,   ACCESS_OPEN},
  {"/api/restart",       HTTP_POST, handleRestart,      ACCESS_OPEN},
  {"/api/usage-info",    HTTP_GET,  handleUsageInfo,    ACCESS_OPEN},
  {"/api/usage-consent", HTTP_POST, handleUsageConsent, ACCESS_OPEN},
};

// Matches everything, so they have to be registered last
static const WebRoute FALLBACK_ROUTES[] = {
  {"/*", HTTP_GET,  handleNotFound, ACCESS_OPEN},
  {"/*", HTTP_POST, handleNotFound, ACCESS_OPEN},
};

template <size_t N>
static void registerAll(httpd_handle_t server, const WebRoute (&routes)[N]) {
  registerRoutes(server, routes, N);
}

void webSetup() {
  httpd_config_t config = HTTPD_DEFAULT_CONFIG();
  config.max_uri_handlers = 28;
  config.stack_size = 10240;
  config.uri_match_fn = httpd_uri_match_wildcard;
  config.lru_purge_enable = true;
  config.recv_wait_timeout = 30;  // for large firmware uploads
  config.send_wait_timeout = 30;  // for live updates over a slow connection
  config.close_fn = onWebSessionClosed;

  httpd_handle_t server = nullptr;
  esp_err_t err = httpd_start(&server, &config);
  if (err != ESP_OK) {
    ESP_LOGE("Web", "Failed to start HTTP server: %s", esp_err_to_name(err));
    return;
  }
  registerAll(server, ROUTES);
  registerSettingsRoutes(server);
  registerAll(server, FALLBACK_ROUTES);
  ESP_LOGI("Web", "HTTP server started");
}

void webLoop() {
  webEventsLoop();
}
