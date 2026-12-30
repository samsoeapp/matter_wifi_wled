/*
 * Matter WiFi WLED Bridge - System Metrics
 */

#pragma once

#include <ArduinoJson.h>

// How busy the chip is and how full its memories are. Only call it from the web
// server task: the processor load is measured between two calls.
void readSystemMetrics(JsonDocument& doc);
