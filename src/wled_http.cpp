/*
 * Matter WiFi WLED Bridge - WLED HTTP Requests Implementation
 *
 * Uses ESP-IDF's esp_http_client (native, no Arduino SSL dependency).
 */

#include "wled_http.h"
#include "http_json_reader.h"

#include <Arduino.h>
#include <esp_http_client.h>

// presets.json nests playlists and segments deeper than ArduinoJson expects
static const uint8_t JSON_NESTING_LIMIT = 20;

static esp_http_client_handle_t openClient(const char* host, uint16_t port, const char* path,
                                           esp_http_client_method_t method, int timeoutMs) {
  char url[128];
  snprintf(url, sizeof(url), "http://%s:%u%s", host, port, path);

  esp_http_client_config_t config = {};
  config.url = url;
  config.method = method;
  config.timeout_ms = timeoutMs;
  return esp_http_client_init(&config);
}

bool wledGetJson(const char* host, uint16_t port, const char* path, const JsonDocument& filter,
                 JsonDocument& out, int timeoutMs) {
  esp_http_client_handle_t client = openClient(host, port, path, HTTP_METHOD_GET, timeoutMs);
  if (!client) return false;

  bool ok = false;
  if (esp_http_client_open(client, 0) == ESP_OK &&
      esp_http_client_fetch_headers(client) >= 0 &&
      esp_http_client_get_status_code(client) == 200) {
    HttpJsonReader reader(client);
    ok = !deserializeJson(out, reader, DeserializationOption::Filter(filter),
                          DeserializationOption::NestingLimit(JSON_NESTING_LIMIT));
  }
  esp_http_client_close(client);
  esp_http_client_cleanup(client);
  return ok;
}

bool wledPostState(const char* host, uint16_t port, const JsonDocument& payload, int timeoutMs) {
  esp_http_client_handle_t client =
      openClient(host, port, "/json/state", HTTP_METHOD_POST, timeoutMs);
  if (!client) {
    ESP_LOGE("WLED", "Failed to init HTTP client for %s", host);
    return false;
  }

  String body;
  serializeJson(payload, body);
  esp_http_client_set_header(client, "Content-Type", "application/json");
  esp_http_client_set_post_field(client, body.c_str(), body.length());

  esp_err_t err = esp_http_client_perform(client);
  int status = esp_http_client_get_status_code(client);
  esp_http_client_cleanup(client);

  if (err == ESP_OK && status == 200) return true;
  ESP_LOGW("WLED", "POST to %s failed: err=%s status=%d", host, esp_err_to_name(err), status);
  return false;
}
