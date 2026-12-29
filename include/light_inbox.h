/*
 * Matter WiFi WLED Bridge - Light Inbox
 *
 * Turns the stream of attribute changes that Matter produces for one light into
 * commands. A single tap in a smart home app can change several attributes over
 * a few hundred ms: "on" moves the level 254 -> 1 -> 254, for instance. The
 * inbox waits until the values settle, except for plain on and off.
 *
 * Not thread safe: the owner locks around every call.
 */

#pragma once

#include "wled_protocol.h"

#include <stdint.h>

class LightInbox {
public:
  void reset();

  // A Matter attribute of the light changed
  void onAttribute(uint32_t cluster, uint32_t attribute, uint32_t value, uint32_t nowMs);

  // Something is waiting to be taken
  bool hasPending() const { return powerDirty || levelDirty || colorDirty; }

  // Grows with every change, to notice one that arrives during take()
  uint32_t changeCount() const { return changes; }

  // Get the next command, if one is ready
  bool take(uint32_t nowMs, bool instantOn, LightCommand& command);

  // The light changed in WLED: remember what Matter was told
  void adopt(bool on, uint8_t level);

private:
  bool     power;
  bool     powerTaken;     // value of the last command, to recognise a change
  uint8_t  level;
  uint8_t  hue, saturation;
  uint16_t x, y;
  uint16_t mirek;
  uint8_t  colorMode;
  bool     powerDirty, levelDirty, colorDirty;
  uint32_t changes;
  uint32_t firstChangeMs;
  uint32_t lastChangeMs;

  bool onColorAttribute(uint32_t attribute, uint32_t value);
  void fillColor(LightCommand& command) const;
};
