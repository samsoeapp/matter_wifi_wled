/*
 * Matter WiFi WLED Bridge - Sharing Options of a WLED Device
 */

#pragma once

#include <ArduinoJson.h>
#include <stdint.h>

// Ask a WLED device what can be shared of it: fills `out` with its name, type
// and MAC address, and its segments and presets. Returns false if the device
// doesn't answer.
bool readWledOptions(const char* host, uint16_t port, JsonDocument& out);
