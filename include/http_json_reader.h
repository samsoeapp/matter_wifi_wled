/*
 * Matter WiFi WLED Bridge - streaming HTTP reader for ArduinoJson
 *
 * Lets deserializeJson() parse a response while it comes in. WLED's state and
 * presets.json grow with the number of segments and presets and can be larger
 * than a sensible buffer. Use after esp_http_client_open() and
 * esp_http_client_fetch_headers().
 */

#pragma once

#include <esp_http_client.h>
#include <stddef.h>
#include <stdint.h>

class HttpJsonReader {
public:
  explicit HttpJsonReader(esp_http_client_handle_t c) : client(c) {}

  int read() {
    if (pos >= len) {
      pos = 0;
      len = esp_http_client_read(client, buf, sizeof(buf));
      if (len <= 0) {
        len = 0;
        return -1;
      }
    }
    return static_cast<uint8_t>(buf[pos++]);
  }

  size_t readBytes(char* out, size_t n) {
    size_t i = 0;
    for (; i < n; i++) {
      int c = read();
      if (c < 0) break;
      out[i] = static_cast<char>(c);
    }
    return i;
  }

private:
  esp_http_client_handle_t client;
  char buf[256];
  int  len = 0;
  int  pos = 0;
};
