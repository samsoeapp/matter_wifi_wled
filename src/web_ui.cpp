/*
 * Matter WiFi WLED Bridge - Web UI & WiFi Manager Implementation
 *
 * Provides:
 * - Captive portal AP for initial WiFi setup
 * - Configuration web UI (the page itself is in web/)
 * - REST API: GET/POST /api/config, POST /api/factory-reset
 * - WLED discovery API: GET /api/wled/discover, GET /api/wled/options
 * - Status API: GET /api/status (includes Matter pairing info)
 * - SSE event stream: GET /api/events (replaces polling for live updates)
 *
 * Uses the ESP-IDF native HTTP server (esp_http_server) for async request
 * handling and SSE support.  The server runs in its own FreeRTOS task
 * so webLoop() no longer needs to pump handleClient().
 */

#include "web_ui.h"
#include "log_buffer.h"
#include "config_store.h"
#include "usage_reporter.h"
#include "wled_output.h"
#include "wled_discovery.h"
#include "matter_manager.h"
#include "web_assets.h"
#include "web_wled_options.h"
#include "color_convert.h"

#include <WiFi.h>
#include <DNSServer.h>
#include <esp_http_server.h>
#include <ArduinoJson.h>
#include <Preferences.h>
#include <Update.h>
#include <esp_netif.h>

static httpd_handle_t httpServer = nullptr;
static DNSServer dnsServer;
static bool apMode = false;
static bool serverStarted = false;

// WiFi credentials stored in NVS
static String wifiSSID;
static String wifiPass;

// ── WiFi connectivity check ─────────────────────────────────────────────────
// Once Matter starts, it takes ownership of the WiFi esp_netif interface.
// Arduino's WiFi.status() may report WIFI_MODE_NULL (state 254) even though
// the device is fully connected at the IP layer.  Query esp_netif directly
// to get the true connection state (same approach as WLED-MM's Network.cpp
// with the externalWiFiManager flag).
bool isWiFiConnected() {
  // If Matter hasn't started yet, Arduino's WiFi object is still authoritative
  if (!matterIsStarted()) {
    return WiFi.status() == WL_CONNECTED;
  }
  // After Matter starts, query esp_netif directly
  esp_netif_t *sta = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
  if (sta) {
    esp_netif_ip_info_t ip_info;
    if (esp_netif_get_ip_info(sta, &ip_info) == ESP_OK && ip_info.ip.addr != 0) {
      return true;
    }
  }
  return false;
}

// Get the STA IP address string, querying esp_netif when Matter owns WiFi.
static String getStaIPString() {
  if (!matterIsStarted()) {
    return WiFi.localIP().toString();
  }
  esp_netif_t *sta = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
  if (sta) {
    esp_netif_ip_info_t ip_info;
    if (esp_netif_get_ip_info(sta, &ip_info) == ESP_OK && ip_info.ip.addr != 0) {
      char buf[16];
      esp_ip4addr_ntoa(&ip_info.ip, buf, sizeof(buf));
      return String(buf);
    }
  }
  return String("0.0.0.0");
}

// Get the SSID, falling back to stored credentials when Arduino can't report it.
static String getStaSSID() {
  if (!matterIsStarted()) {
    return WiFi.SSID();
  }
  // After Matter takes over WiFi, WiFi.SSID() may return empty.
  // Use the stored credential as fallback.
  String ssid = WiFi.SSID();
  if (ssid.length() == 0) {
    ssid = wifiSSID;
  }
  return ssid;
}

static const int MAX_BODY_LENGTH = 12288;

// ---- Helper: read full POST body from esp_http_server request ----
static String readRequestBody(httpd_req_t *req) {
  int contentLen = req->content_len;
  if (contentLen <= 0) return String();

  // Avoid running out of memory. The largest valid request is a full config.
  if (contentLen > MAX_BODY_LENGTH) return String();

  String body;
  body.reserve(contentLen);
  char buf[256];
  int remaining = contentLen;

  while (remaining > 0) {
    int toRead = (remaining < (int)sizeof(buf)) ? remaining : (int)sizeof(buf);
    int ret = httpd_req_recv(req, buf, toRead);
    if (ret <= 0) {
      if (ret == HTTPD_SOCK_ERR_TIMEOUT) continue;  // retry on timeout
      break;
    }
    body.concat(buf, ret);
    remaining -= ret;
  }
  return body;
}

// ---- Helper: send JSON string as response ----
static esp_err_t sendJson(httpd_req_t *req, const String& json) {
  httpd_resp_set_type(req, "application/json");
  return httpd_resp_send(req, json.c_str(), json.length());
}

// ---- Helper: send a short JSON error ----
static esp_err_t sendJsonError(httpd_req_t *req, int status, const char* msg) {
  httpd_resp_set_status(req, status == 400 ? "400 Bad Request" : "500 Internal Server Error");
  httpd_resp_set_type(req, "application/json");
  String body = "{\"error\":\"";
  body += msg;
  body += "\"}";
  return httpd_resp_send(req, body.c_str(), body.length());
}

// ---- Helper: load WiFi creds from NVS ----
static void loadWifiCreds() {
  Preferences p;
  if (!p.begin("mtwled_wifi", false)) {
    ESP_LOGW("Web", "WiFi NVS namespace init failed");
    return;
  }
  wifiSSID = p.getString("ssid", "");
  wifiPass = p.getString("pass", "");
  p.end();
}

static void saveWifiCreds(const String& ssid, const String& pass) {
  Preferences p;
  p.begin("mtwled_wifi", false);
  p.putString("ssid", ssid);
  p.putString("pass", pass);
  p.end();
}

// ── Route handlers ──────────────────────────────────────────────────────────

// GET / — Serve the main page
static esp_err_t handleRoot(httpd_req_t *req) {
  httpd_resp_set_type(req, "text/html");
  httpd_resp_set_hdr(req, "Content-Encoding", "gzip");
  return httpd_resp_send(req, reinterpret_cast<const char*>(WEB_PAGE_GZ), sizeof(WEB_PAGE_GZ));
}

static String buildStatusJson();
static String buildLightStateJson();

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

  String json;
  serializeJson(doc, json);
  return sendJson(req, json);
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
  String json;
  serializeJson(doc, json);
  return sendJson(req, json);
}

// GET /api/config
static esp_err_t handleConfigGet(httpd_req_t *req) {
  JsonDocument doc;
  configStore.toJson(doc);

  String json;
  serializeJson(doc, json);
  return sendJson(req, json);
}

// POST /api/config
static esp_err_t handleConfigPost(httpd_req_t *req) {
  String body = readRequestBody(req);
  if (body.length() == 0) {
    return sendJsonError(req, 400, "The configuration is missing or too large");
  }

  JsonDocument doc;
  DeserializationError err = deserializeJson(doc, body);

  if (err) {
    ESP_LOGE("Web", "JSON parse error: %s", err.c_str());
    String resp = "{\"error\":\"Invalid JSON: ";
    resp += err.c_str();
    resp += "\"}";
    httpd_resp_set_status(req, "400 Bad Request");
    return sendJson(req, resp);
  }

  const char* error = configStore.replaceFromJson(doc.as<JsonVariantConst>());
  if (error) {
    ESP_LOGW("Web", "Config rejected: %s", error);
    return sendJsonError(req, 400, error);
  }
  ESP_LOGI("Web", "Config saved: %d WLED devices", configStore.getLightCount());
  return sendJson(req, "{\"ok\":true}");
}

// POST /api/wifi
static esp_err_t handleWifiPost(httpd_req_t *req) {
  String body = readRequestBody(req);
  if (body.length() == 0) {
    return sendJsonError(req, 400, "No body");
  }

  JsonDocument doc;
  DeserializationError err = deserializeJson(doc, body);

  if (err) {
    return sendJsonError(req, 400, "Invalid JSON");
  }

  String ssid = doc["ssid"] | "";
  String pass = doc["password"] | "";

  if (ssid.length() == 0) {
    return sendJsonError(req, 400, "SSID required");
  }

  saveWifiCreds(ssid, pass);
  sendJson(req, "{\"ok\":true}");

  // Restart after a short delay to let the response be sent
  delay(1000);
  ESP.restart();
  return ESP_OK;
}

// POST /api/matter-reset
static esp_err_t handleMatterReset(httpd_req_t *req) {
  sendJson(req, "{\"ok\":true}");
  delay(500);
  matterFactoryReset();  // calls esp_restart()
  return ESP_OK;
}

// POST /api/factory-reset
static esp_err_t handleFactoryReset(httpd_req_t *req) {
  configStore.factoryReset();

  // Also clear WiFi credentials
  Preferences p;
  p.begin("mtwled_wifi", false);
  p.clear();
  p.end();

  sendJson(req, "{\"ok\":true}");

  delay(500);
  matterFactoryReset();  // also erases Matter NVS and restarts
  return ESP_OK;
}

// POST /api/restart
static esp_err_t handleRestart(httpd_req_t *req) {
  sendJson(req, "{\"ok\":true}");
  delay(1000);
  ESP.restart();
  return ESP_OK;
}

// GET /api/logs — return recent log ring buffer as plain text
static esp_err_t handleLogs(httpd_req_t *req) {
  size_t sz = logBufferSize();
  if (sz == 0) {
    httpd_resp_set_type(req, "text/plain; charset=utf-8");
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    return httpd_resp_send(req, "(log buffer empty)", HTTPD_RESP_USE_STRLEN);
  }
  char *tmp = static_cast<char *>(malloc(sz + 1));
  if (!tmp) {
    httpd_resp_set_status(req, "500 Internal Server Error");
    return httpd_resp_send(req, "OOM", HTTPD_RESP_USE_STRLEN);
  }
  size_t len = logBufferRead(tmp, sz + 1);
  httpd_resp_set_type(req, "text/plain; charset=utf-8");
  httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
  esp_err_t err = httpd_resp_send(req, tmp, static_cast<ssize_t>(len));
  free(tmp);
  return err;
}

// POST /api/logs/clear — zero the ring buffer
static esp_err_t handleLogsClear(httpd_req_t *req) {
  logBufferClear();
  return sendJson(req, "{\"ok\":true}");
}

// Leaves the network to the upload, also when that fails halfway
struct WledTrafficPause {
  WledTrafficPause() { wledOutput.pause(); }
  ~WledTrafficPause() { wledOutput.resume(); }
};

// POST /api/ota — multipart firmware upload
static esp_err_t handleOta(httpd_req_t *req) {
  int contentLen = req->content_len;
  if (contentLen <= 0) {
    httpd_resp_set_status(req, "400 Bad Request");
    return httpd_resp_send(req, "No content", HTTPD_RESP_USE_STRLEN);
  }

  ESP_LOGI("OTA", "OTA upload start (%d bytes)", contentLen);
  WledTrafficPause pause;

  // Extract multipart boundary from Content-Type header
  char contentType[128] = {0};
  if (httpd_req_get_hdr_value_str(req, "Content-Type", contentType, sizeof(contentType)) != ESP_OK) {
    httpd_resp_set_status(req, "400 Bad Request");
    return httpd_resp_send(req, "Missing Content-Type", HTTPD_RESP_USE_STRLEN);
  }

  char *boundaryPtr = strstr(contentType, "boundary=");
  if (!boundaryPtr) {
    httpd_resp_set_status(req, "400 Bad Request");
    return httpd_resp_send(req, "Missing boundary", HTTPD_RESP_USE_STRLEN);
  }
  boundaryPtr += 9;  // skip "boundary="

  // Build the full boundary markers
  String boundary = String("--") + boundaryPtr;
  String endBoundary = boundary + "--";

  // State machine for multipart parsing
  enum ParseState { SEEK_HEADER_END, WRITING, DONE };
  ParseState state = SEEK_HEADER_END;

  if (!Update.begin(UPDATE_SIZE_UNKNOWN)) {
    ESP_LOGE("OTA", "Update.begin failed: %s", Update.errorString());
    httpd_resp_set_status(req, "500 Internal Server Error");
    return httpd_resp_send(req, "Update.begin failed", HTTPD_RESP_USE_STRLEN);
  }

  // Accumulator for finding header end and boundary markers
  String accum;
  accum.reserve(512);

  char buf[1024];
  int remaining = contentLen;
  bool updateOk = true;

  while (remaining > 0) {
    int toRead = (remaining < (int)sizeof(buf)) ? remaining : (int)sizeof(buf);
    int ret = httpd_req_recv(req, buf, toRead);
    if (ret <= 0) {
      if (ret == HTTPD_SOCK_ERR_TIMEOUT) continue;
      ESP_LOGE("OTA", "Receive error: %d", ret);
      updateOk = false;
      break;
    }
    remaining -= ret;

    if (state == SEEK_HEADER_END) {
      // Accumulate until we find the blank line after MIME headers (\r\n\r\n)
      accum.concat(buf, ret);
      int headerEnd = accum.indexOf("\r\n\r\n");
      if (headerEnd >= 0) {
        // Everything after \r\n\r\n is firmware data
        int dataStart = headerEnd + 4;
        int dataLen = accum.length() - dataStart;
        if (dataLen > 0) {
          // Check if the end boundary is within this chunk
          int endIdx = accum.indexOf(endBoundary, dataStart);
          if (endIdx >= 0) {
            dataLen = endIdx - dataStart;
            // Strip trailing \r\n before boundary
            if (dataLen >= 2 && accum[dataStart + dataLen - 2] == '\r' && accum[dataStart + dataLen - 1] == '\n') {
              dataLen -= 2;
            }
            if (dataLen > 0) {
              Update.write((uint8_t*)accum.c_str() + dataStart, dataLen);
            }
            state = DONE;
          } else {
            Update.write((uint8_t*)accum.c_str() + dataStart, dataLen);
            state = WRITING;
          }
        } else {
          state = WRITING;
        }
        accum = "";  // free memory
      }
    } else if (state == WRITING) {
      // Check if this chunk contains the end boundary
      accum.concat(buf, ret);

      int endIdx = accum.indexOf(endBoundary);
      if (endIdx >= 0) {
        // Write everything up to (but not including) the boundary
        int dataLen = endIdx;
        // Strip trailing \r\n before boundary
        if (dataLen >= 2 && accum[dataLen - 2] == '\r' && accum[dataLen - 1] == '\n') {
          dataLen -= 2;
        }
        if (dataLen > 0) {
          if (Update.write((uint8_t*)accum.c_str(), dataLen) != (size_t)dataLen) {
            ESP_LOGE("OTA", "Update.write failed: %s", Update.errorString());
            updateOk = false;
          }
        }
        state = DONE;
        accum = "";
      } else {
        // Write all but the last (boundary.length + 4) bytes to handle
        // boundaries that span chunk edges
        int safe = accum.length() - (boundary.length() + 4);
        if (safe > 0) {
          if (Update.write((uint8_t*)accum.c_str(), safe) != (size_t)safe) {
            ESP_LOGE("OTA", "Update.write failed: %s", Update.errorString());
            updateOk = false;
            break;
          }
          accum.remove(0, safe);
        }
      }
    }
    // state == DONE: just drain remaining bytes
  }

  // If we ended in WRITING state (no end boundary found), flush remaining data
  if (state == WRITING && accum.length() > 0) {
    int endIdx = accum.indexOf(boundary);
    int dataLen = (endIdx >= 0) ? endIdx : accum.length();
    // Strip trailing \r\n
    if (dataLen >= 2 && accum[dataLen - 2] == '\r' && accum[dataLen - 1] == '\n') {
      dataLen -= 2;
    }
    if (dataLen > 0) {
      if (Update.write((uint8_t*)accum.c_str(), dataLen) != (size_t)dataLen) {
        ESP_LOGE("OTA", "Update.write failed: %s", Update.errorString());
        updateOk = false;
      }
    }
  }

  if (updateOk && Update.end(true)) {
    ESP_LOGI("OTA", "OTA upload complete");
    httpd_resp_send(req, "OK", HTTPD_RESP_USE_STRLEN);
    delay(1000);
    ESP.restart();
  } else {
    ESP_LOGE("OTA", "Update.end failed: %s", Update.errorString());
    httpd_resp_set_status(req, "500 Internal Server Error");
    httpd_resp_send(req, "OTA update failed", HTTPD_RESP_USE_STRLEN);
  }

  return ESP_OK;
}

// ── SSE (Server-Sent Events) — async push from webLoop() ───────────────────
//
// The SSE handler sends HTTP headers + initial state, then stores the
// socket fd and async request handle.  webLoop() periodically checks
// for state changes and pushes events via httpd_socket_send().  This
// avoids blocking an httpd worker thread for the SSE connection lifetime.
//
// Only one SSE client is supported at a time (typical for a config UI).
// If a new client connects, the old one is closed.

// Snapshot of status fields for change detection
struct StatusSnapshot {
  bool     connected;
  bool     apMode;
  bool     matterStarted;
  uint8_t  lightCount;
};

// Compact light state snapshot for change detection (avoids full JSON compare)
struct LightSnapshot {
  bool    known;
  bool    reachable;
  bool    powerOn;
  uint8_t brightness;
  uint8_t r, g, b, w;
};

// SSE client state
static int          sseFd        = -1;   // socket fd, -1 = no client
static httpd_req_t *sseAsyncReq  = nullptr;

// Snapshots for change detection (updated from webLoop)
static StatusSnapshot sseLastStatus = {};
static LightSnapshot  sseLastLights[MAX_LIGHTS] = {};
static uint8_t        sseLastCount = 0;
static unsigned long  sseLastKeepalive = 0;

// Build a status SSE data payload (same fields as GET /api/status)
static String buildStatusJson() {
  JsonDocument doc;
  doc["wifi"] = isWiFiConnected() ? getStaSSID() : "Not connected";
  if (isWiFiConnected()) {
    doc["ip"] = getStaIPString();
  }
  doc["apMode"] = apMode;

  if (configStore.getLightCount() == 0) {
    doc["matter"] = "Disabled - no lights configured";
  } else if (matterIsStarted()) {
    doc["matter"] = "Running";
  } else {
    doc["matter"] = isWiFiConnected() ? "Disabled - nothing shared yet" : "Waiting for WiFi...";
  }

  doc["lightCount"] = configStore.getLightCount();
  doc["freeHeap"] = esp_get_free_heap_size();
  doc["minFreeHeap"] = esp_get_minimum_free_heap_size();

  if (matterIsStarted()) {
    char code[13];
    matterGetPairingCode(code, sizeof(code));
    doc["pairingCode"] = code;

    char qr[28];
    matterGetQRPayload(qr, sizeof(qr));
    doc["qrPayload"] = qr;
  }

  String json;
  serializeJson(doc, json);
  return json;
}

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
static String buildLightStateJson() {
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

// Take a snapshot of current status for change detection
static StatusSnapshot takeStatusSnapshot() {
  StatusSnapshot s;
  s.connected          = isWiFiConnected();
  s.apMode             = apMode;
  s.matterStarted      = matterIsStarted();
  s.lightCount         = configStore.getLightCount();
  return s;
}

static bool statusChanged(const StatusSnapshot& a, const StatusSnapshot& b) {
  return a.connected != b.connected
      || a.apMode != b.apMode
      || a.matterStarted != b.matterStarted
      || a.lightCount != b.lightCount;
}

static void takeLightSnapshot(LightSnapshot* out, uint8_t count) {
  for (uint8_t i = 0; i < count; i++) out[i] = takeLampSnapshot(i);
}

static bool lightsChanged(const LightSnapshot* a, const LightSnapshot* b, uint8_t count) {
  return memcmp(a, b, count * sizeof(LightSnapshot)) != 0;
}

// Close the current SSE client and release async request
static void sseCloseClient() {
  if (sseFd >= 0 && httpServer) {
    httpd_sess_trigger_close(httpServer, sseFd);
  }
  if (sseAsyncReq) {
    httpd_req_async_handler_complete(sseAsyncReq);
    sseAsyncReq = nullptr;
  }
  sseFd = -1;
}

// Send raw SSE-formatted data on the stored socket.
// Returns true on success, false on failure (client gone).
static bool sseSendRaw(const char* buf, size_t len) {
  if (sseFd < 0 || !httpServer) return false;
  // httpd_socket_send returns bytes sent, or <0 on error
  int sent = httpd_socket_send(httpServer, sseFd, buf, len, 0);
  return (sent >= 0 && (size_t)sent == len);
}

static bool sseSendEvent(const char* event, const String& data) {
  String msg = "event: ";
  msg += event;
  msg += "\ndata: ";
  msg += data;
  msg += "\n\n";
  return sseSendRaw(msg.c_str(), msg.length());
}

// Global session close callback — registered in httpd_config_t.close_fn.
// Called for EVERY session close, so we check if it's our SSE client.
// IMPORTANT: when close_fn is set, the server does NOT close the socket
// itself — we must call close(sockfd).
static void sseSessionCloseCb(httpd_handle_t hd, int sockfd) {
  if (sockfd == sseFd) {
    ESP_LOGI("Web", "SSE client disconnected (fd %d)", sockfd);
    if (sseAsyncReq) {
      httpd_req_async_handler_complete(sseAsyncReq);
      sseAsyncReq = nullptr;
    }
    sseFd = -1;
  }
  close(sockfd);
}

// GET /api/events — SSE event stream
// Sends HTTP headers + initial events via raw socket, stores fd for async push.
// We use httpd_req_async_handler_begin() first, then raw socket writes for
// both headers and body.  This avoids chunked transfer encoding so that
// subsequent sseSendRaw() calls produce a clean continuous byte stream.
static esp_err_t handleEvents(httpd_req_t *req) {
  // If there's already an SSE client, close the old one
  if (sseFd >= 0) {
    ESP_LOGW("Web", "Replacing existing SSE client (fd %d)", sseFd);
    sseCloseClient();
  }

  // Get the socket fd and create an async request copy BEFORE sending anything.
  // This prevents esp_http_server from closing the session when the handler returns.
  int fd = httpd_req_to_sockfd(req);
  httpd_req_t *asyncReq = nullptr;
  esp_err_t ret = httpd_req_async_handler_begin(req, &asyncReq);
  if (ret != ESP_OK) {
    ESP_LOGE("Web", "Failed to begin async handler: %s", esp_err_to_name(ret));
    httpd_resp_send_408(req);
    return ESP_FAIL;
  }

  // Build full HTTP response: headers + initial SSE events, sent as raw bytes.
  // No chunked transfer encoding — just a continuous stream.
  String statusEvt = "event: status\ndata: " + buildStatusJson() + "\n\n";
  String lightEvt  = "event: lightstate\ndata: " + buildLightStateJson() + "\n\n";

  String resp = "HTTP/1.1 200 OK\r\n"
                "Content-Type: text/event-stream\r\n"
                "Cache-Control: no-cache\r\n"
                "Connection: keep-alive\r\n"
                "\r\n";
  resp += statusEvt;
  resp += lightEvt;

  int sent = httpd_socket_send(httpServer, fd, resp.c_str(), resp.length(), 0);
  if (sent < 0 || (size_t)sent != resp.length()) {
    ESP_LOGW("Web", "SSE client disconnected during initial send");
    httpd_req_async_handler_complete(asyncReq);
    return ESP_OK;
  }

  // Store the SSE client state
  sseFd       = fd;
  sseAsyncReq = asyncReq;
  sseLastStatus = takeStatusSnapshot();
  sseLastCount = configStore.getLightCount();
  takeLightSnapshot(sseLastLights, sseLastCount);
  sseLastKeepalive = millis();

  ESP_LOGI("Web", "SSE client connected (fd %d)", fd);
  return ESP_OK;
}

// Called from webLoop() to push SSE events when state changes
static void ssePollAndPush() {
  if (sseFd < 0) return;

  // Keep the SSE session alive — update the LRU counter so esp_http_server
  // doesn't purge this long-lived connection when other clients connect.
  httpd_sess_update_lru_counter(httpServer, sseFd);

  bool changed = false;

  // Check status changes
  StatusSnapshot curStatus = takeStatusSnapshot();
  if (statusChanged(sseLastStatus, curStatus)) {
    sseLastStatus = curStatus;
    if (!sseSendEvent("status", buildStatusJson())) {
      ESP_LOGW("Web", "SSE send failed (status), closing");
      sseCloseClient();
      return;
    }
    changed = true;
  }

  // Check light state changes
  uint8_t curCount = configStore.getLightCount();
  LightSnapshot curLights[MAX_LIGHTS] = {};
  takeLightSnapshot(curLights, curCount);

  if (curCount != sseLastCount || lightsChanged(sseLastLights, curLights, curCount)) {
    sseLastCount = curCount;
    memcpy(sseLastLights, curLights, sizeof(sseLastLights));
    if (!sseSendEvent("lightstate", buildLightStateJson())) {
      ESP_LOGW("Web", "SSE send failed (lightstate), closing");
      sseCloseClient();
      return;
    }
    changed = true;
  }

  // Keepalive every ~15 seconds if no events were sent
  if (!changed && millis() - sseLastKeepalive >= 15000) {
    sseLastKeepalive = millis();
    if (!sseSendRaw(": keepalive\n\n", 13)) {
      ESP_LOGW("Web", "SSE keepalive failed, closing");
      sseCloseClient();
      return;
    }
  }

  if (changed) {
    sseLastKeepalive = millis();
  }
}

// GET /api/usage-info
static esp_err_t handleUsageInfo(httpd_req_t *req) {
  return sendJson(req, usageGetInfoJson());
}

// POST /api/usage-consent
static esp_err_t handleUsageConsent(httpd_req_t *req) {
  String body = readRequestBody(req);
  if (body.length() == 0) {
    return sendJsonError(req, 400, "No body");
  }

  JsonDocument doc;
  if (deserializeJson(doc, body)) {
    return sendJsonError(req, 400, "Invalid JSON");
  }

  bool consent = doc["consent"] | false;
  bool remember = doc["remember"] | false;
  usageSaveConsent(consent, remember);
  return sendJson(req, "{\"ok\":true}");
}

// Catch-all handler for captive portal redirect / 404
static esp_err_t handleNotFound(httpd_req_t *req) {
  if (apMode) {
    httpd_resp_set_status(req, "302 Found");
    httpd_resp_set_hdr(req, "Location", "http://192.168.4.1/");
    return httpd_resp_send(req, "Redirecting to captive portal", HTTPD_RESP_USE_STRLEN);
  }
  httpd_resp_set_status(req, "404 Not Found");
  return httpd_resp_send(req, "Not found", HTTPD_RESP_USE_STRLEN);
}

// ── Setup API routes ────────────────────────────────────────────────────────
static void setupRoutes() {
  // GET /
  static const httpd_uri_t rootUri = {
    .uri       = "/",
    .method    = HTTP_GET,
    .handler   = handleRoot,
    .user_ctx  = nullptr
  };
  httpd_register_uri_handler(httpServer, &rootUri);

  // GET /api/status
  static const httpd_uri_t statusUri = {
    .uri       = "/api/status",
    .method    = HTTP_GET,
    .handler   = handleStatus,
    .user_ctx  = nullptr
  };
  httpd_register_uri_handler(httpServer, &statusUri);

  // GET /api/lights/state
  static const httpd_uri_t lightStateUri = {
    .uri       = "/api/lights/state",
    .method    = HTTP_GET,
    .handler   = handleLightState,
    .user_ctx  = nullptr
  };
  httpd_register_uri_handler(httpServer, &lightStateUri);

  // GET /api/wled/discover
  static const httpd_uri_t discoverUri = {
    .uri       = "/api/wled/discover",
    .method    = HTTP_GET,
    .handler   = handleWledDiscover,
    .user_ctx  = nullptr
  };
  httpd_register_uri_handler(httpServer, &discoverUri);

  // GET /api/wled/options
  static const httpd_uri_t wledOptionsUri = {
    .uri       = "/api/wled/options",
    .method    = HTTP_GET,
    .handler   = handleWledOptions,
    .user_ctx  = nullptr
  };
  httpd_register_uri_handler(httpServer, &wledOptionsUri);

  // GET /api/config
  static const httpd_uri_t configGetUri = {
    .uri       = "/api/config",
    .method    = HTTP_GET,
    .handler   = handleConfigGet,
    .user_ctx  = nullptr
  };
  httpd_register_uri_handler(httpServer, &configGetUri);

  // POST /api/config
  static const httpd_uri_t configPostUri = {
    .uri       = "/api/config",
    .method    = HTTP_POST,
    .handler   = handleConfigPost,
    .user_ctx  = nullptr
  };
  httpd_register_uri_handler(httpServer, &configPostUri);

  // POST /api/wifi
  static const httpd_uri_t wifiPostUri = {
    .uri       = "/api/wifi",
    .method    = HTTP_POST,
    .handler   = handleWifiPost,
    .user_ctx  = nullptr
  };
  httpd_register_uri_handler(httpServer, &wifiPostUri);

  // POST /api/matter-reset
  static const httpd_uri_t matterResetUri = {
    .uri       = "/api/matter-reset",
    .method    = HTTP_POST,
    .handler   = handleMatterReset,
    .user_ctx  = nullptr
  };
  httpd_register_uri_handler(httpServer, &matterResetUri);

  // POST /api/factory-reset
  static const httpd_uri_t factoryResetUri = {
    .uri       = "/api/factory-reset",
    .method    = HTTP_POST,
    .handler   = handleFactoryReset,
    .user_ctx  = nullptr
  };
  httpd_register_uri_handler(httpServer, &factoryResetUri);

  // POST /api/restart
  static const httpd_uri_t restartUri = {
    .uri       = "/api/restart",
    .method    = HTTP_POST,
    .handler   = handleRestart,
    .user_ctx  = nullptr
  };
  httpd_register_uri_handler(httpServer, &restartUri);

  // GET /api/logs
  static const httpd_uri_t logsUri = {
    .uri       = "/api/logs",
    .method    = HTTP_GET,
    .handler   = handleLogs,
    .user_ctx  = nullptr
  };
  httpd_register_uri_handler(httpServer, &logsUri);

  // POST /api/logs/clear
  static const httpd_uri_t logsClearUri = {
    .uri       = "/api/logs/clear",
    .method    = HTTP_POST,
    .handler   = handleLogsClear,
    .user_ctx  = nullptr
  };
  httpd_register_uri_handler(httpServer, &logsClearUri);

  // POST /api/ota
  static const httpd_uri_t otaUri = {
    .uri       = "/api/ota",
    .method    = HTTP_POST,
    .handler   = handleOta,
    .user_ctx  = nullptr
  };
  httpd_register_uri_handler(httpServer, &otaUri);

  // GET /api/events — SSE event stream
  static const httpd_uri_t eventsUri = {
    .uri       = "/api/events",
    .method    = HTTP_GET,
    .handler   = handleEvents,
    .user_ctx  = nullptr
  };
  httpd_register_uri_handler(httpServer, &eventsUri);

  // GET /api/usage-info
  static const httpd_uri_t usageInfoUri = {
    .uri       = "/api/usage-info",
    .method    = HTTP_GET,
    .handler   = handleUsageInfo,
    .user_ctx  = nullptr
  };
  httpd_register_uri_handler(httpServer, &usageInfoUri);

  // POST /api/usage-consent
  static const httpd_uri_t usageConsentUri = {
    .uri       = "/api/usage-consent",
    .method    = HTTP_POST,
    .handler   = handleUsageConsent,
    .user_ctx  = nullptr
  };
  httpd_register_uri_handler(httpServer, &usageConsentUri);
}

// ── Public functions ────────────────────────────────────────────────────────

void webSetup() {
  loadWifiCreds();

  if (wifiSSID.length() > 0) {
    // Try to connect to stored WiFi — STA only (no softAP).
    // Starting a softAP here causes WiFi mode toggling that conflicts with
    // Matter's WiFi driver and mDNS binding.
    ESP_LOGI("Web", "Connecting to WiFi: %s", wifiSSID.c_str());
    WiFi.mode(WIFI_STA);
    WiFi.begin(wifiSSID.c_str(), wifiPass.c_str());

    // Wait for connection (non-blocking, with timeout)
    unsigned long start = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - start < 15000) {
      delay(500);
    }

    if (WiFi.status() == WL_CONNECTED) {
      ESP_LOGI("Web", "WiFi connected: %s", WiFi.localIP().toString().c_str());
      apMode = false;
    } else {
      // Failed to connect — fall back to AP mode for configuration
      ESP_LOGW("Web", "WiFi connection failed, starting AP mode for setup");
      WiFi.mode(WIFI_AP);
      WiFi.softAP("MatterWLED-Setup", "");
      apMode = true;
    }
  } else {
    // No WiFi configured - start AP mode only
    ESP_LOGI("Web", "No WiFi configured, starting AP mode");
    WiFi.mode(WIFI_AP);
    WiFi.softAP("MatterWLED-Setup", "");
    apMode = true;
  }

  if (apMode) {
    // Start DNS server for captive portal
    dnsServer.start(53, "*", WiFi.softAPIP());
  }

  // Configure and start the ESP-IDF HTTP server
  httpd_config_t config = HTTPD_DEFAULT_CONFIG();
  config.max_uri_handlers = 20;
  config.stack_size = 10240;
  config.uri_match_fn = httpd_uri_match_wildcard;
  config.lru_purge_enable = true;
  // Increase recv timeout for large OTA uploads
  config.recv_wait_timeout = 30;
  // Generous send timeout for SSE keepalive on congested link
  config.send_wait_timeout = 30;
  // Global session close callback for SSE client disconnect detection.
  // Note: when close_fn is set, we are responsible for calling close(sockfd).
  config.close_fn = sseSessionCloseCb;

  esp_err_t err = httpd_start(&httpServer, &config);
  if (err == ESP_OK) {
    setupRoutes();

    // Register catch-all wildcard handler last (matches everything not matched above)
    static const httpd_uri_t catchAllGet = {
      .uri       = "/*",
      .method    = HTTP_GET,
      .handler   = handleNotFound,
      .user_ctx  = nullptr
    };
    httpd_register_uri_handler(httpServer, &catchAllGet);

    static const httpd_uri_t catchAllPost = {
      .uri       = "/*",
      .method    = HTTP_POST,
      .handler   = handleNotFound,
      .user_ctx  = nullptr
    };
    httpd_register_uri_handler(httpServer, &catchAllPost);

    serverStarted = true;
    ESP_LOGI("Web", "HTTP server started%s", apMode ? " (AP mode with captive portal)" : "");
  } else {
    ESP_LOGE("Web", "Failed to start HTTP server: %s", esp_err_to_name(err));
  }
}

void webLoop() {
  if (apMode) {
    dnsServer.processNextRequest();
  }

  // The ESP-IDF HTTP server runs in its own task, so no handleClient() needed.

  // Push SSE events if state changed
  ssePollAndPush();

  // Check if WiFi reconnected (use esp_netif-aware helper, not WiFi.status())
  static bool wasConnected = false;
  bool nowConnected = isWiFiConnected();
  if (!wasConnected && nowConnected) {
    wasConnected = true;
    if (apMode) {
      apMode = false;
      WiFi.softAPdisconnect(true);
    }
    ESP_LOGI("Web", "WiFi connected: %s", getStaIPString().c_str());
  } else if (wasConnected && !nowConnected) {
    wasConnected = false;
  }
}
