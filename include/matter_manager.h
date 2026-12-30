/*
 * Matter WiFi WLED Bridge - Matter Manager
 *
 * Runs the Matter (Project CHIP) stack as a bridge. Every lamp, segment or
 * preset the user shares occupies one slot, which is one bridged device in the
 * smart home app: a color light, or a switch for a preset.
 *
 * Everything except matterGet...() has to be called from the Arduino loop task.
 *
 * Uses WiFi-only on-network commissioning (no BLE required).
 * Compatible with Apple Home, Google Home, and Amazon Alexa.
 *
 * Based on the Matter over WiFi usermod from:
 * https://github.com/netmindz/WLED-MM/tree/matter-over-wifi/usermods/matter_over_wifi/
 */

#pragma once

#include "bridge_config.h"
#include "wled_protocol.h"

#include <Arduino.h>

enum MatterSlotKind : uint8_t {
  SLOT_FREE,
  SLOT_LAMP,
  SLOT_SEGMENT,
  SLOT_PRESET,
};

struct MatterSlot {
  MatterSlotKind kind;
  uint8_t  light;        // index of the WLED device in the configuration
  uint8_t  wledId;       // segment or preset ID in WLED
  uint16_t endpointId;
  char     name[33];
};

static const uint8_t MATTER_SLOTS = MAX_SHARED_PARTS;

// ── Life cycle ───────────────────────────────────────────────────────────────

// Prepare the Matter node, if the configuration shares anything. Call once from
// setup(), before WiFi starts.
void matterSetup(const BridgeConfig& config);

// Make the smart home app show exactly what the configuration shares. Starts
// the Matter stack when it is first needed, so WiFi has to be connected.
void matterConfigure(const BridgeConfig& config);

// Call from the main loop
void matterLoop();

bool matterIsStarted();

// Devices left out because the bridge is short on memory
uint8_t matterNotSharedCount();

// Unpair from all smart home apps and restart. WiFi credentials and the
// configuration stay. May be called from any task.
void matterFactoryReset();

// ── Commands from the smart home app ─────────────────────────────────────────

const MatterSlot& matterSlot(uint8_t slot);

// Get the next command for a lamp or segment, if one is ready
bool matterTakeLightCommand(uint8_t slot, bool instantOn, LightCommand& command);

// Get a settled preset command for a WLED device: `preset` was switched on or off
bool matterTakePresetCommand(uint8_t light, uint8_t& preset, bool& on);

// True while a command for this slot waits to be taken
bool matterHasPending(uint8_t slot);

// ── Reports to the smart home app ────────────────────────────────────────────

void matterReportLight(uint8_t slot, const LightView& view, bool withColor);

// Which preset / playlist a WLED device shows (-1: none)
void matterReportPresets(uint8_t light, bool powerOn, int preset, int playlist);

// An unreachable device appears as not responding
void matterReportReachable(uint8_t slot, bool reachable);

// ── Pairing ──────────────────────────────────────────────────────────────────

void matterGetPairingCode(char* out, size_t outLen);
void matterGetQRPayload(char* out, size_t outLen);
