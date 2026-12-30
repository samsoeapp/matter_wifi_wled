/*
 * Matter WiFi WLED Bridge - Web Requests
 *
 * Reading requests and sending answers, shared by all parts of the web server.
 */

#pragma once

#include <Arduino.h>
#include <ArduinoJson.h>
#include <esp_http_server.h>

// Read a JSON body. On a problem it answers the request and returns false.
bool readJsonBody(httpd_req_t *req, JsonDocument& doc);

esp_err_t sendJson(httpd_req_t *req, const String& json);
esp_err_t sendJson(httpd_req_t *req, const JsonDocument& doc);
esp_err_t sendOk(httpd_req_t *req);

// `message` is shown to the user
esp_err_t sendJsonError(httpd_req_t *req, int status, const char* message);
