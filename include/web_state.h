/*
 * Matter WiFi WLED Bridge - State Shown on the Web Page
 */

#pragma once

#include "matter_homes.h"

#include <Arduino.h>
#include <ArduinoJson.h>

// What decides whether the page needs a new status
struct StatusSnapshot {
  bool    connected;
  bool    setupMode;
  bool    matterStarted;
  uint8_t lightCount;
  uint8_t notShared;
  MatterHomes homes;
};

struct LightSnapshot {
  bool    known;
  bool    reachable;
  bool    powerOn;
  uint8_t brightness;
  uint8_t r, g, b, w;
};

StatusSnapshot takeStatusSnapshot();
bool statusChanged(const StatusSnapshot& a, const StatusSnapshot& b);

void takeLightSnapshot(LightSnapshot* out, uint8_t count);
bool lightsChanged(const LightSnapshot* a, const LightSnapshot* b, uint8_t count);

String buildStatusJson();
String buildLightStateJson();

// Adds "pairingCode" and "qrPayload"
void addPairingCodes(JsonObject json);
