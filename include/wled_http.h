/*
 * Matter WiFi WLED Bridge - WLED HTTP Requests
 */

#pragma once

#include <ArduinoJson.h>
#include <stdint.h>

// GET a JSON document, keeping only what the filter lets through.
// `path` starts with a slash.
bool wledGetJson(const char* host, uint16_t port, const char* path, const JsonDocument& filter,
                 JsonDocument& out, int timeoutMs);

// POST to /json/state
bool wledPostState(const char* host, uint16_t port, const JsonDocument& payload, int timeoutMs);
