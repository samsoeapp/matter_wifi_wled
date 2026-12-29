/*
 * Matter WiFi WLED Bridge - Matter Manager
 *
 * Manages the Matter (Project CHIP) stack using a Bridge architecture.
 * An Aggregator endpoint holds Bridged Node endpoints, each composited
 * with Extended Color Light — giving each WLED device its own name in
 * Google Home, Apple Home, and Alexa.
 *
 * Uses WiFi-only on-network commissioning (no BLE required).
 * Compatible with Apple Home, Google Home, and Amazon Alexa.
 *
 * Based on the Matter over WiFi usermod from:
 * https://github.com/netmindz/WLED-MM/tree/matter-over-wifi/usermods/matter_over_wifi/
 */

#pragma once

#include <Arduino.h>
#include "config_store.h"

// Initialize Matter node and endpoints (call from setup())
void matterSetup();

// Start the Matter stack (call after WiFi STA connects)
void matterStart();

// Process Matter state changes in the main loop
void matterLoop();

// Called when WiFi connects (starts Matter if deferred)
void matterOnWifiConnected();

// Check if Matter stack has started
bool matterIsStarted();

// Check if the device has been commissioned to a Matter fabric
bool matterIsCommissioned();

// Get the current state of a light (set by Matter commands)
const LightState& matterGetLightState(uint8_t index);

// Report the state read from a WLED device to the Matter fabric. Only pushes
// what changed, unless force is set. Call from the Arduino loop only.
// state.brightness is the level (1-254), also when the light is off.
void matterReportState(uint8_t index, const LightState& state, bool force);

// Fetch a settled preset command for a light. presetId is the WLED preset to
// activate, or to leave when on is false. Returns false when there is none.
bool matterTakePresetCommand(uint8_t light, uint8_t& presetId, bool& on);

// True while a preset command for this light waits to be fetched
bool matterPresetPending(uint8_t light);

// Report which preset / playlist is active on a WLED device (-1: none).
// Call from the Arduino loop only.
void matterReportPreset(uint8_t light, bool powerOn, int preset, int playlist);

// True when the light configuration changed and a restart is needed
bool matterRestartNeeded();

// True while a Matter command for this light is still waiting to be applied
bool matterHasPending(uint8_t index);

// Incremented for every applied Matter command / color command
uint32_t matterCommandSeq(uint8_t index);
uint32_t matterColorSeq(uint8_t index);

// Signal that light config has changed (requires restart)
void matterReconfigure();

// Get the 11-digit manual pairing code for a light endpoint
void matterGetPairingCode(char* out, size_t outLen);

// Get the QR code payload string (MT:XXXXX format)
void matterGetQRPayload(char* out, size_t outLen);

// Get the Matter endpoint ID for a light index (0 if not yet assigned)
uint16_t matterGetEndpointId(uint8_t index);

// Perform a Matter-only factory reset (preserves WiFi credentials)
void matterFactoryReset();
