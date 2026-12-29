/*
 * Matter WiFi WLED Bridge - WLED Output
 *
 * Keeps the WLED devices and Matter in step, in both directions: delivers the
 * commands of the smart home apps to WLED and reports back what changes there.
 *
 * Runs in the Arduino loop. Requests to WLED block it, so timeouts are short
 * and at most one device is read per call.
 */

#pragma once

#include "bridge_config.h"
#include "matter_manager.h"
#include "wled_live.h"
#include "wled_protocol.h"

#include <Arduino.h>

class WledOutput {
public:
  // Start working with a configuration. Has to follow matterConfigure() with
  // the same one, and `config` has to stay valid.
  void configure(const BridgeConfig& config);

  // Deliver commands and read changes. Call from the main loop.
  void update();

  // Let go of the configuration and close all connections
  void stop();

  // Hold all traffic, e.g. during a firmware upload. May be called from any task.
  void pause() { paused = true; }
  void resume() { paused = false; }

  // For the web page, so called from another task. Returns false while the state of the device is unknown.
  bool getLampView(uint8_t light, LightView& view) const;
  bool isReachable(uint8_t light) const { return light < MAX_LIGHTS && !devices[light].offline; }

private:
  struct Device {
    WledState     state;
    bool          known;          // `state` was read at least once
    bool          offline;
    uint8_t       readErrors;     // consecutive
    uint32_t      nextReadMs;
    uint32_t      holdReadsMs;    // WLED is still busy with a command until then
    uint32_t      lastCommandMs;  // when a light command was last delivered
    uint32_t      nextLinkMs;     // earliest next attempt to get live updates
    PresetTracker preset;
    WledLiveLink  link;

    uint8_t  presetToSend;        // 0 if none
    bool     offToSend;           // the active preset was switched off
    uint8_t  presetErrors;
    uint32_t nextPresetMs;
  };

  // Delivery to one light in the smart home app
  struct Delivery {
    bool         queued;
    LightCommand command;
    uint8_t      errors;
    uint32_t     nextAttemptMs;
    bool         shownValid;      // `shown` is what Matter has
    LightView    shown;
    bool         reachable;
    bool         reachableValid;  // `reachable` is what Matter has
  };

  const BridgeConfig* config = nullptr;
  volatile bool paused = false;
  Device   devices[MAX_LIGHTS] = {};
  Delivery deliveries[MATTER_SLOTS] = {};
  uint8_t  nextDevice = 0;

  void deliverLight(uint8_t slot);
  bool sendLight(uint8_t slot);
  void takePresetCommand(uint8_t light);
  void deliverPreset(uint8_t light);

  void listen(uint8_t light);
  void connectLink(uint8_t light);
  bool isBusy(uint8_t light) const;
  void readNextDevice();
  bool readDevice(uint8_t light);
  void onReadFailed(uint8_t light);

  void reportDevice(uint8_t light, int exceptSlot);
  void reportLight(uint8_t slot);
  void reportReachable(uint8_t slot, bool reachable);
};

extern WledOutput wledOutput;
