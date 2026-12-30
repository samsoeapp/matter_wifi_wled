/*
 * Matter WiFi WLED Bridge - Web Requests Implementation
 */

#include "web_request.h"

// The largest valid request is a full configuration
static const int MAX_BODY_LENGTH = 12288;

static String readBody(httpd_req_t *req) {
  int remaining = req->content_len;
  String body;
  if (remaining <= 0 || remaining > MAX_BODY_LENGTH || !body.reserve(remaining)) return String();

  char buf[256];
  while (remaining > 0) {
    int ret = httpd_req_recv(req, buf, min(remaining, static_cast<int>(sizeof(buf))));
    if (ret == HTTPD_SOCK_ERR_TIMEOUT) continue;
    if (ret <= 0) return String();
    body.concat(buf, ret);
    remaining -= ret;
  }
  return body;
}

bool readJsonBody(httpd_req_t *req, JsonDocument& doc) {
  String body = readBody(req);
  if (body.length() == 0) {
    sendJsonError(req, 400, "The request is empty or too large");
    return false;
  }
  DeserializationError err = deserializeJson(doc, body);
  if (err) {
    ESP_LOGE("Web", "JSON parse error: %s", err.c_str());
    sendJsonError(req, 400, "The request isn't valid JSON");
    return false;
  }
  return true;
}

esp_err_t sendJson(httpd_req_t *req, const String& json) {
  httpd_resp_set_type(req, "application/json");
  return httpd_resp_send(req, json.c_str(), json.length());
}

esp_err_t sendJson(httpd_req_t *req, const JsonDocument& doc) {
  String json;
  serializeJson(doc, json);
  return sendJson(req, json);
}

esp_err_t sendOk(httpd_req_t *req) {
  return sendJson(req, String("{\"ok\":true}"));
}

static const char* statusLine(int status) {
  switch (status) {
    case 400: return "400 Bad Request";
    case 401: return "401 Unauthorized";
    case 409: return "409 Conflict";
    case 429: return "429 Too Many Requests";
    default:  return "500 Internal Server Error";
  }
}

esp_err_t sendJsonError(httpd_req_t *req, int status, const char* message) {
  JsonDocument doc;
  doc["error"] = message;
  httpd_resp_set_status(req, statusLine(status));
  return sendJson(req, doc);
}
