/*
 * Matter WiFi WLED Bridge - WLED Output Implementation
 */

#include "wled_output.h"
#include "wifi_manager.h"
#include "wled_http.h"

WledOutput wledOutput;

// An offline device must not hold up the others for long
static const int HTTP_TIMEOUT_MS = 2000;

static const uint32_t RETRY_MS = 1000;
static const uint8_t  MAX_ATTEMPTS = 5;

// How often to read a device: without live updates, with them, and offline
static const uint32_t READ_INTERVAL_MS = 1500;
static const uint32_t READ_INTERVAL_LIVE_MS = 30000;
static const uint32_t READ_INTERVAL_OFFLINE_MS = 15000;
static const uint8_t  READ_ERRORS_OFFLINE = 3;

// Time WLED needs before its state shows the result of a command. Presets are
// loaded from its file system.
static const uint32_t HOLD_AFTER_COMMAND_MS = 300;
static const uint32_t HOLD_AFTER_PRESET_MS = 1000;

// Every live link takes a socket here and one of the few places WLED has
static const uint8_t  MAX_LIVE_LINKS = 8;
static const uint32_t LINK_RETRY_MS = 60000;

// Switching a preset off turns the light off, unless the same scene also
// controls the light itself
static const uint32_t PRESET_OFF_IGNORE_MS = 2000;

static bool isDue(uint32_t timeMs) {
  return static_cast<int32_t>(millis() - timeMs) >= 0;
}

static int segmentOf(const MatterSlot& slot) {
  return slot.kind == SLOT_SEGMENT ? slot.wledId : WHOLE_LAMP;
}

// ── Life cycle ───────────────────────────────────────────────────────────────

void WledOutput::configure(const BridgeConfig& newConfig) {
  stop();
  config = &newConfig;
  for (Device& device : devices) {
    device = {};
    device.preset.reset();
    device.nextReadMs = device.nextLinkMs = device.nextPresetMs = device.holdReadsMs = millis();
  }
  for (Delivery& delivery : deliveries) {
    delivery = {};
    delivery.nextAttemptMs = millis();
  }
  nextDevice = 0;
}

void WledOutput::stop() {
  for (Device& device : devices) device.link.close();
  config = nullptr;
}

void WledOutput::update() {
  if (!config || paused || !isWiFiConnected()) return;

  for (uint8_t slot = 0; slot < MATTER_SLOTS; slot++) deliverLight(slot);
  for (uint8_t light = 0; light < config->lightCount; light++) {
    takePresetCommand(light);
    deliverPreset(light);
    listen(light);
  }
  readNextDevice();
}

bool WledOutput::getLampView(uint8_t light, LightView& view) const {
  const BridgeConfig* current = config;  // the loop may clear it meanwhile
  if (!current || light >= current->lightCount || !devices[light].known) return false;
  return viewLight(devices[light].state, WHOLE_LAMP, current->lights[light].type, view);
}

// ── Lights: Matter to WLED ───────────────────────────────────────────────────

void WledOutput::deliverLight(uint8_t slotIndex) {
  const MatterSlot& slot = matterSlot(slotIndex);
  if (slot.kind != SLOT_LAMP && slot.kind != SLOT_SEGMENT) return;
  Delivery& delivery = deliveries[slotIndex];

  LightCommand command;
  if (matterTakeLightCommand(slotIndex, config->lights[slot.light].instantOn, command)) {
    if (delivery.queued) {
      mergeCommand(delivery.command, command);
    } else {
      delivery.command = command;
      delivery.queued = true;
      delivery.errors = 0;
    }
    delivery.nextAttemptMs = millis();
  }
  if (!delivery.queued || !isDue(delivery.nextAttemptMs)) return;

  if (sendLight(slotIndex)) {
    delivery.queued = false;
  } else if (++delivery.errors < MAX_ATTEMPTS) {
    delivery.nextAttemptMs = millis() + RETRY_MS;
  } else {
    // Give up: don't switch a light minutes later when it comes back
    ESP_LOGW("WLED", "%s: command dropped", config->lights[slot.light].wledHost);
    delivery.queued = false;
    delivery.shownValid = false;
  }
}

bool WledOutput::sendLight(uint8_t slotIndex) {
  const MatterSlot& slot = matterSlot(slotIndex);
  const LightConfig& light = config->lights[slot.light];
  Device& device = devices[slot.light];
  if (!device.known && !readDevice(slot.light)) return false;

  WledState expected = device.state;
  JsonDocument payload;
  applyCommand(deliveries[slotIndex].command, segmentOf(slot), light, expected, payload);
  if (payload.isNull()) return true;  // the segment was removed in WLED
  if (!wledPostState(light.wledHost, light.wledPort, payload, HTTP_TIMEOUT_MS)) return false;

  device.state = expected;
  device.lastCommandMs = millis();
  device.holdReadsMs = device.nextReadMs = millis() + HOLD_AFTER_COMMAND_MS;

  // Matter already has the new state of this light, but not what the command
  // did to the others on the same device
  Delivery& delivery = deliveries[slotIndex];
  delivery.shownValid = viewLight(expected, segmentOf(slot), light.type, delivery.shown);
  reportDevice(slot.light, slotIndex);
  return true;
}

// ── Presets: Matter to WLED ──────────────────────────────────────────────────

void WledOutput::takePresetCommand(uint8_t light) {
  Device& device = devices[light];
  uint8_t preset;
  bool on;
  if (!matterTakePresetCommand(light, preset, on)) return;

  bool isActive = device.preset.active() == preset || device.state.playlist == preset;
  bool lightCommanded =
      device.lastCommandMs != 0 && millis() - device.lastCommandMs < PRESET_OFF_IGNORE_MS;
  device.presetToSend = on ? preset : 0;
  device.offToSend = !on && isActive && !lightCommanded;
  device.presetErrors = 0;
  device.nextPresetMs = millis();
  device.nextReadMs = millis();  // corrects the switches if there is nothing to send
}

void WledOutput::deliverPreset(uint8_t light) {
  Device& device = devices[light];
  if (device.presetToSend == 0 && !device.offToSend) return;
  if (!isDue(device.nextPresetMs)) return;

  JsonDocument payload;
  payload["on"] = device.presetToSend != 0;
  if (device.presetToSend != 0) payload["ps"] = device.presetToSend;

  const LightConfig& target = config->lights[light];
  if (wledPostState(target.wledHost, target.wledPort, payload, HTTP_TIMEOUT_MS)) {
    ESP_LOGI("WLED", "%s: preset %u", target.wledHost, device.presetToSend);
  } else if (++device.presetErrors < MAX_ATTEMPTS) {
    device.nextPresetMs = millis() + RETRY_MS;
    return;
  } else {
    ESP_LOGW("WLED", "%s: preset command dropped", target.wledHost);
  }
  device.presetToSend = 0;
  device.offToSend = false;
  device.holdReadsMs = device.nextReadMs = millis() + HOLD_AFTER_PRESET_MS;
}

// ── WLED to Matter ───────────────────────────────────────────────────────────

void WledOutput::listen(uint8_t light) {
  Device& device = devices[light];
  if (device.link.isIdle()) return;
  bool wasOpen = device.link.isOpen();
  bool changed = device.link.poll(millis());
  bool lost = wasOpen && !device.link.isOpen();
  if (changed || lost) device.nextReadMs = millis();
}

void WledOutput::connectLink(uint8_t light) {
  Device& device = devices[light];
  const LightConfig& target = config->lights[light];
  if (!target.liveUpdates || !device.link.isIdle() || !isDue(device.nextLinkMs)) return;

  uint8_t inUse = 0;
  for (const Device& other : devices) {
    if (!other.link.isIdle()) inUse++;
  }
  if (inUse >= MAX_LIVE_LINKS) return;
  device.nextLinkMs = millis() + LINK_RETRY_MS;
  device.link.connect(target.wledHost, target.wledPort, millis());
}

// An undelivered command is newer than anything WLED can tell us
bool WledOutput::isBusy(uint8_t light) const {
  const Device& device = devices[light];
  if (device.presetToSend != 0 || device.offToSend) return true;
  for (uint8_t i = 0; i < MATTER_SLOTS; i++) {
    const MatterSlot& slot = matterSlot(i);
    if (slot.kind == SLOT_FREE || slot.light != light) continue;
    if (deliveries[i].queued || matterHasPending(i)) return true;
  }
  return false;
}

void WledOutput::readNextDevice() {
  for (uint8_t n = 0; n < config->lightCount; n++) {
    uint8_t light = (nextDevice + n) % config->lightCount;
    Device& device = devices[light];
    if (!isDue(device.nextReadMs) || !isDue(device.holdReadsMs) || isBusy(light)) continue;

    nextDevice = (light + 1) % config->lightCount;
    if (readDevice(light)) {
      reportDevice(light, -1);
      connectLink(light);
    }
    return;  // one request per call keeps the loop responsive
  }
}

bool WledOutput::readDevice(uint8_t light) {
  Device& device = devices[light];
  const LightConfig& target = config->lights[light];

  JsonDocument filter, json;
  buildStateFilter(filter);
  if (!wledGetJson(target.wledHost, target.wledPort, "/json/state", filter, json,
                   HTTP_TIMEOUT_MS) ||
      !readWledState(json, device.state)) {
    onReadFailed(light);
    return false;
  }

  if (device.offline) ESP_LOGI("WLED", "%s is reachable again", target.wledHost);
  device.known = true;
  device.offline = false;
  device.readErrors = 0;
  device.preset.update(device.state, target.keepPreset);
  device.nextReadMs =
      millis() + (device.link.isOpen() ? READ_INTERVAL_LIVE_MS : READ_INTERVAL_MS);
  return true;
}

void WledOutput::onReadFailed(uint8_t light) {
  Device& device = devices[light];
  if (device.readErrors < READ_ERRORS_OFFLINE) device.readErrors++;
  if (device.readErrors < READ_ERRORS_OFFLINE) {
    device.nextReadMs = millis() + READ_INTERVAL_MS;
    return;
  }

  device.nextReadMs = millis() + READ_INTERVAL_OFFLINE_MS;
  if (device.offline) return;
  ESP_LOGW("WLED", "%s is offline", config->lights[light].wledHost);
  device.offline = true;
  device.link.close();
  device.nextLinkMs = millis();
  for (uint8_t i = 0; i < MATTER_SLOTS; i++) {
    const MatterSlot& slot = matterSlot(i);
    if (slot.kind != SLOT_FREE && slot.light == light) reportReachable(i, false);
  }
}

// ── Reporting to Matter ──────────────────────────────────────────────────────

void WledOutput::reportDevice(uint8_t light, int exceptSlot) {
  for (uint8_t i = 0; i < MATTER_SLOTS; i++) {
    const MatterSlot& slot = matterSlot(i);
    if (slot.kind == SLOT_FREE || slot.light != light || i == exceptSlot) continue;
    if (slot.kind == SLOT_PRESET) {
      reportReachable(i, true);
    } else {
      reportLight(i);
    }
  }
  const Device& device = devices[light];
  matterReportPresets(light, device.state.on, device.preset.active(), device.state.playlist);
}

void WledOutput::reportLight(uint8_t slotIndex) {
  const MatterSlot& slot = matterSlot(slotIndex);
  Delivery& delivery = deliveries[slotIndex];
  LightView view;
  bool exists = viewLight(devices[slot.light].state, segmentOf(slot),
                          config->lights[slot.light].type, view);
  reportReachable(slotIndex, exists);
  if (!exists || delivery.queued || matterHasPending(slotIndex)) return;

  const LightView& shown = delivery.shown;
  bool all = !delivery.shownValid;
  bool powerOrLevel = all || view.on != shown.on || view.level != shown.level;
  bool color = all || !(view.color == shown.color) || view.mirek != shown.mirek;
  if (!powerOrLevel && !color) return;

  matterReportLight(slotIndex, view, color);
  delivery.shown = view;
  delivery.shownValid = true;
}

void WledOutput::reportReachable(uint8_t slotIndex, bool reachable) {
  Delivery& delivery = deliveries[slotIndex];
  if (delivery.reachableValid && delivery.reachable == reachable) return;
  delivery.reachable = reachable;
  delivery.reachableValid = true;
  matterReportReachable(slotIndex, reachable);
}
