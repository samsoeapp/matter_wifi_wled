/*
 * Matter WiFi WLED Bridge - Web Routes
 *
 * Connects addresses to their handlers and asks for the PIN where needed.
 */

#pragma once

#include <esp_http_server.h>
#include <stddef.h>

enum RouteAccess : uint8_t {
  ACCESS_OPEN,
  ACCESS_PIN,
  ACCESS_PIN_EXCEPT_SETUP,  // the hotspot for first setup has a password already
};

struct WebRoute {
  const char* uri;
  httpd_method_t method;
  esp_err_t (*handler)(httpd_req_t *req);
  RouteAccess access;
};

// The routes have to stay in memory as long as the server runs
void registerRoutes(httpd_handle_t server, const WebRoute* routes, size_t count);
