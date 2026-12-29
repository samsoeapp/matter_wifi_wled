/*
 * Matter WiFi WLED Bridge - WLED Output
 *
 * Controls WLED devices via their JSON API over HTTP.
 * Each configured light maps to a WLED device on the network.
 * Sends HTTP POST to /json/state to set color, brightness, and on/off, and
 * polls the same endpoint so that changes made in WLED itself reach Matter.
 */

#pragma once

#include <Arduino.h>
#include "config_store.h"

class WledOutput {
public:
  /**
   * Initialize the output subsystem.
   * Call after configStore.begin() and WiFi is available.
   */
  void begin();

  /**
   * Update all WLED devices from light states.
   * Called at a fixed rate from the main loop.
   * Only sends to lights that received a new Matter command.
   */
  void update(const LightConfig* lights, const LightState* states, uint8_t count);

  /**
   * Read back the state of at most one WLED device per call and report
   * changes to Matter. Skips lights with an undelivered Matter command.
   */
  void poll(const LightConfig* lights, uint8_t count);

  /**
   * Stop all output and release resources.
   */
  void stop();

  /**
   * Return true if the output subsystem is initialized and active.
   */
  bool isRunning() const { return initialized; }

private:
  bool initialized = false;

  struct DeviceState {
    uint32_t sentSeq;         // last delivered matterCommandSeq()
    uint32_t sentColorSeq;    // last delivered matterColorSeq()
    uint32_t sendErrors;      // consecutive failed sends
    uint32_t pollErrors;      // consecutive failed polls
    uint32_t nextSendMs;      // earliest next send (after a failure)
    uint32_t nextPollMs;      // earliest next poll
    uint32_t lastCommandMs;   // when a light command was last delivered
    uint8_t  presetToSend;    // preset to activate, 0 if none
    uint8_t  presetErrors;    // consecutive failed preset sends
    bool     offToSend;       // the active preset was switched off
    int16_t  activePreset;    // from the last poll, -1 if none
    int16_t  activePlaylist;
    bool     forceReport;     // push the next poll to Matter unconditionally
  };
  DeviceState devices[MAX_LIGHTS] = {};
  uint8_t pollIndex = 0;

  // Send state to a single WLED device via HTTP POST
  bool sendToWled(const LightConfig& cfg, const LightState& state, bool withColor);

  // Send a JSON body to a single WLED device via HTTP POST
  bool postToWled(const LightConfig& cfg, const char* payload, size_t length);

  // Deliver a preset switched in Matter, once the light's own commands are out
  void updatePreset(uint8_t index, const LightConfig& cfg);

  // Read on/off, brightness, color and active preset from a single WLED device
  bool readFromWled(const LightConfig& cfg, LightState& state, int& preset, int& playlist);
};

extern WledOutput wledOutput;
