/*
 * Matter WiFi WLED Bridge - Firmware Upload
 */

#pragma once

#include <esp_http_server.h>

// POST /api/ota - install a firmware file sent as a form, then restart
esp_err_t handleFirmwareUpload(httpd_req_t *req);
