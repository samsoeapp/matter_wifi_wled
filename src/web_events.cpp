/*
 * Matter WiFi WLED Bridge - Live Updates to the Web Page, Implementation
 */

#include "web_events.h"
#include "config_store.h"
#include "web_state.h"

#include <Arduino.h>
#include <lwip/sockets.h>

// ── SSE (Server-Sent Events) — async push from webEventsLoop() ───────────
//
// The SSE handler sends HTTP headers + initial state, then stores the
// socket fd and async request handle.  webEventsLoop() periodically checks
// for state changes and pushes events via httpd_socket_send().  This
// avoids blocking an httpd worker thread for the SSE connection lifetime.
//
// Only one SSE client is supported at a time (typical for a config UI).
// If a new client connects, the old one is closed.

// SSE client state
static httpd_handle_t httpServer = nullptr;
static int          sseFd        = -1;   // socket fd, -1 = no client
static httpd_req_t *sseAsyncReq  = nullptr;

// Snapshots for change detection (updated from webLoop)
static StatusSnapshot sseLastStatus = {};
static LightSnapshot  sseLastLights[MAX_LIGHTS] = {};
static uint8_t        sseLastCount = 0;
static unsigned long  sseLastKeepalive = 0;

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
void onWebSessionClosed(httpd_handle_t server, int sockfd) {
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
esp_err_t handleEvents(httpd_req_t *req) {
  httpServer = req->handle;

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

// Called from webEventsLoop() to push SSE events when state changes
void webEventsLoop() {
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
