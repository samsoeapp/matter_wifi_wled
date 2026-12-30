/*
 * Matter WiFi WLED Bridge - Paired Smart Home Apps
 *
 * Which smart home apps the bridge is paired with, whether they follow it at
 * the moment, and pairing with another one.
 */

#pragma once

#include <stdint.h>

static const uint8_t MAX_HOMES = 5;  // CONFIG_MAX_FABRICS

struct MatterHome {
  uint16_t vendorId;
  char     label[33];  // name of the home, if the app shares it
  bool     connected;  // the app is subscribed to changes
};

struct MatterHomes {
  uint8_t    count;
  MatterHome homes[MAX_HOMES];
  bool       pairingOpen;  // another app can be added right now
};

// Call regularly from the loop task, once the Matter stack runs
void matterHomesUpdate();

MatterHomes matterHomes();

// Let another app pair during the next 15 minutes. Any task.
void matterOpenPairing();

// "Apple Home" and the like
const char* homeAppName(uint16_t vendorId);

// False for a pairing that only stores the bridge, like the one of Apple Keychain
bool homeAppStaysConnected(uint16_t vendorId);
