/*
 * Matter WiFi WLED Bridge - Web Routes Implementation
 */

#include "web_routes.h"
#include "bridge_settings.h"
#include "web_request.h"
#include "wifi_manager.h"

// Only used by the web server task
static PinGuard sPinGuard;

static bool needsPin(const WebRoute& route) {
  if (route.access == ACCESS_PIN_EXCEPT_SETUP) return !wifiInSetupMode();
  return route.access == ACCESS_PIN;
}

// Sent as a header, which a page on another website can't add
static PinGuard::Result checkPin(httpd_req_t *req) {
  char entered[PIN_MAX_LENGTH + 1] = {};
  esp_err_t err = httpd_req_get_hdr_value_str(req, "X-Pin", entered, sizeof(entered));
  if (err != ESP_OK && err != ESP_ERR_HTTPD_RESULT_TRUNC) entered[0] = '\0';
  if (err == ESP_ERR_HTTPD_RESULT_TRUNC) strlcpy(entered, "x", sizeof(entered));  // too long
  return sPinGuard.check(settingsPin(), entered, millis());
}

static esp_err_t handleRoute(httpd_req_t *req) {
  const WebRoute& route = *static_cast<const WebRoute*>(req->user_ctx);
  if (!needsPin(route)) return route.handler(req);

  switch (checkPin(req)) {
    case PinGuard::ACCEPTED: return route.handler(req);
    case PinGuard::MISSING:  return sendJsonError(req, 401, "Enter the PIN");
    case PinGuard::BLOCKED:
      return sendJsonError(req, 429, "Too many wrong PINs. Wait a minute and try again.");
    default:
      ESP_LOGW("Web", "Wrong PIN for %s", route.uri);
      return sendJsonError(req, 401, "That PIN isn't right");
  }
}

void registerRoutes(httpd_handle_t server, const WebRoute* routes, size_t count) {
  for (size_t i = 0; i < count; i++) {
    httpd_uri_t uri = {};
    uri.uri = routes[i].uri;
    uri.method = routes[i].method;
    uri.handler = handleRoute;
    uri.user_ctx = const_cast<WebRoute*>(&routes[i]);
    if (httpd_register_uri_handler(server, &uri) != ESP_OK) {
      ESP_LOGE("Web", "Can't register %s", routes[i].uri);
    }
  }
}
