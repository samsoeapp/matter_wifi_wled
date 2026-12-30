/*
 * Matter WiFi WLED Bridge - Settings Page API
 */

#pragma once

#include <esp_http_server.h>

// Everything behind the PIN, except the firmware upload
void registerSettingsRoutes(httpd_handle_t server);
