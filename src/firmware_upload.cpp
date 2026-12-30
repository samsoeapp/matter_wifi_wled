/*
 * Matter WiFi WLED Bridge - Firmware Upload Implementation
 */

#include "firmware_upload.h"
#include "wled_output.h"

#include <Arduino.h>
#include <Update.h>

// Leaves the network to the upload, also when that fails halfway
struct WledTrafficPause {
  WledTrafficPause() { wledOutput.pause(); }
  ~WledTrafficPause() { wledOutput.resume(); }
};

// POST /api/ota — multipart firmware upload
esp_err_t handleFirmwareUpload(httpd_req_t *req) {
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
