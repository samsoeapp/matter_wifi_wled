/*
 * Matter WiFi WLED Bridge - Light Inbox Implementation
 */

#include "light_inbox.h"
#include "color_convert.h"
#include "matter_ids.h"

static const uint32_t SETTLE_MS = 300;
// Don't wait forever, so that dragging a slider still updates the light
static const uint32_t SETTLE_MAX_MS = 1000;

static const uint8_t MAX_LEVEL = 254;

void LightInbox::reset() {
  *this = {};
  power = true;
  powerTaken = true;
  level = MAX_LEVEL;
  x = WHITE_POINT_X;
  y = WHITE_POINT_Y;
  mirek = MIREK_COOLEST;
}

void LightInbox::onAttribute(uint32_t cluster, uint32_t attribute, uint32_t value,
                             uint32_t nowMs) {
  bool wasPending = hasPending();
  changes++;

  if (cluster == MATTER_CL_ON_OFF && attribute == MATTER_AT_ON_OFF) {
    power = value != 0;
    powerDirty = true;
  } else if (cluster == MATTER_CL_LEVEL_CTRL && attribute == MATTER_AT_CURRENT_LEVEL) {
    if (value < 1 || value > MAX_LEVEL) return;
    level = static_cast<uint8_t>(value);
    levelDirty = true;
  } else if (cluster == MATTER_CL_COLOR_CTRL) {
    if (!onColorAttribute(attribute, value)) return;
  } else {
    return;
  }

  if (!wasPending) firstChangeMs = nowMs;
  lastChangeMs = nowMs;
}

bool LightInbox::onColorAttribute(uint32_t attribute, uint32_t value) {
  switch (attribute) {
    case MATTER_AT_CURRENT_HUE: hue = value; break;
    case MATTER_AT_CURRENT_SAT: saturation = value; break;
    case MATTER_AT_CURRENT_X:   x = value; break;
    case MATTER_AT_CURRENT_Y:   y = value; break;
    case MATTER_AT_COLOR_TEMP:  mirek = value; break;
    case MATTER_AT_COLOR_MODE:
      colorMode = value;
      return false;  // comes along with the color itself
    default:
      return false;
  }
  colorDirty = true;
  return true;
}

void LightInbox::fillColor(LightCommand& command) const {
  if (colorMode == MATTER_CM_TEMP) {
    command.colorChange = COLOR_TEMPERATURE;
    command.mirek = mirek;
    return;
  }
  command.colorChange = COLOR_RGB;
  if (colorMode == MATTER_CM_XY) {
    xyToRGB(x, y, command.r, command.g, command.b);
  } else {
    hsvToRGB(hue, saturation, command.r, command.g, command.b);
  }
}

bool LightInbox::take(uint32_t nowMs, bool instantOn, LightCommand& command) {
  if (!hasPending()) return false;
  command = {};
  command.on = power;

  bool switched = powerDirty && power != powerTaken;
  if (switched && (!power || instantOn)) {
    // The level that comes along isn't final yet. It follows when it settles.
    powerDirty = false;
    powerTaken = power;
    return true;
  }

  bool settled = nowMs - lastChangeMs >= SETTLE_MS || nowMs - firstChangeMs >= SETTLE_MAX_MS;
  if (!settled) return false;

  bool send = powerDirty || colorDirty || (levelDirty && power);
  command.setLevel = levelDirty && power;
  command.level = level;
  if (colorDirty) fillColor(command);

  powerDirty = levelDirty = colorDirty = false;
  powerTaken = power;
  return send;  // a level that changes while the light is off is no command
}

void LightInbox::adopt(bool on, uint8_t newLevel) {
  if (!powerDirty) power = powerTaken = on;
  if (!levelDirty) level = newLevel;
}
