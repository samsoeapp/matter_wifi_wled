/*
 * Matter WiFi WLED Bridge - Matter Manager Implementation
 */

#include "matter_manager.h"
#include "color_convert.h"
#include "light_inbox.h"
#include "matter_endpoints.h"
#include "matter_homes.h"
#include "matter_ids.h"
#include "matter_pairing.h"

#include <esp_matter.h>
#include <nvs.h>

// ── Commissioning configuration ──────────────────────────────────────────────
#ifndef MATTER_DEFAULT_PASSCODE
  #define MATTER_DEFAULT_PASSCODE 20202021
#endif
#ifndef MATTER_DEFAULT_DISCRIMINATOR
  #define MATTER_DEFAULT_DISCRIMINATOR 3840
#endif

// While starting, Matter applies its own start-up values. Those aren't commands.
static const uint32_t STARTUP_IGNORE_MS = 5000;

// Scenes can switch several presets of a device at once. Take them together.
static const uint32_t PRESET_SETTLE_MS = 300;

// A bridged light takes several KB. Below this the web server and WiFi suffer.
static const uint32_t MIN_FREE_HEAP = 40 * 1024;

// ── Module state ─────────────────────────────────────────────────────────────
static bool mNodeReady = false;
static bool mStarted = false;
static volatile uint8_t mNotShared = 0;
static uint32_t mStartedAtMs = 0;
static volatile bool mAcceptCommands = false;
static volatile bool mFactoryResetPending = false;

// Task that writes to Matter (the Arduino loop). attribute::update() invokes
// onMatterAttribute() synchronously on the calling task, so our own writes are
// recognised by task. A global "syncing" flag would also discard commands that
// the Matter task handles for other lights at the same moment.
static TaskHandle_t mLoopTask = nullptr;

struct PresetSwitch {
  bool     on;          // value of the Matter attribute
  bool     dirty;       // changed by a Matter command, not handled yet
  bool     synced;      // the attribute was written at least once
  uint32_t order;       // to find the latest of several commands
  uint32_t changedMs;
};

// The Matter task writes inboxes and presets while the loop reads them, and
// looks up slots while the loop changes them. mSlotMux guards all of it.
static portMUX_TYPE mSlotMux = portMUX_INITIALIZER_UNLOCKED;
static MatterSlot   mSlots[MATTER_SLOTS] = {};
static LightInbox   mInboxes[MATTER_SLOTS];
static PresetSwitch mPresets[MATTER_SLOTS] = {};
static uint32_t     mPresetOrder = 0;

// ── Matter SDK callbacks (invoked from the Matter task) ──────────────────────

static bool isTracked(uint32_t cluster) {
  return cluster == MATTER_CL_ON_OFF || cluster == MATTER_CL_LEVEL_CTRL ||
         cluster == MATTER_CL_COLOR_CTRL;
}

static uint32_t numberFrom(uint32_t cluster, uint32_t attribute,
                           const esp_matter_attr_val_t& value) {
  if (cluster == MATTER_CL_ON_OFF) return value.val.b;
  bool is16Bit = cluster == MATTER_CL_COLOR_CTRL &&
                 (attribute == MATTER_AT_CURRENT_X || attribute == MATTER_AT_CURRENT_Y ||
                  attribute == MATTER_AT_COLOR_TEMP);
  return is16Bit ? value.val.u16 : value.val.u8;
}

static esp_err_t onMatterAttribute(esp_matter::attribute::callback_type_t type,
                                   uint16_t endpointId, uint32_t cluster, uint32_t attribute,
                                   esp_matter_attr_val_t *value, void *priv) {
  if (type != esp_matter::attribute::POST_UPDATE || !mAcceptCommands) return ESP_OK;
  if (xTaskGetCurrentTaskHandle() == mLoopTask || !isTracked(cluster)) return ESP_OK;

  uint32_t number = numberFrom(cluster, attribute, *value);
  uint32_t now = millis();
  portENTER_CRITICAL(&mSlotMux);
  for (uint8_t i = 0; i < MATTER_SLOTS; i++) {
    if (mSlots[i].kind == SLOT_FREE || mSlots[i].endpointId != endpointId) continue;
    if (mSlots[i].kind != SLOT_PRESET) {
      mInboxes[i].onAttribute(cluster, attribute, number, now);
    } else if (cluster == MATTER_CL_ON_OFF && attribute == MATTER_AT_ON_OFF) {
      PresetSwitch& preset = mPresets[i];
      preset.on = number != 0;
      preset.dirty = true;
      preset.order = ++mPresetOrder;
      preset.changedMs = now;
    }
    break;
  }
  portEXIT_CRITICAL(&mSlotMux);
  return ESP_OK;
}

static esp_err_t onMatterIdentify(esp_matter::identification::callback_type_t type,
                                  uint16_t endpointId, uint8_t effect, uint8_t variant,
                                  void *priv) {
  return ESP_OK;  // could flash the WLED device; ignored for now
}

static void onMatterEvent(const ChipDeviceEvent *event, intptr_t arg) {
}

// ── Starting ─────────────────────────────────────────────────────────────────

static bool sharesAnything(const BridgeConfig& config) {
  return config.partCount > 0 || countSharedLights(config) > 0;
}

// Read by the SDK, which otherwise reports "TEST_PRODUCT"
static void storeProductName() {
  nvs_handle_t handle;
  if (nvs_open("chip-factory", NVS_READWRITE, &handle) != ESP_OK) return;
  nvs_set_str(handle, "vendor-name", "Matter WLED");
  nvs_set_str(handle, "product-name", "WLED Bridge");
  nvs_commit(handle);
  nvs_close(handle);
}

void matterSetup(const BridgeConfig& config) {
  mLoopTask = xTaskGetCurrentTaskHandle();
  if (mNodeReady) return;
  if (!sharesAnything(config)) {
    ESP_LOGW("Matter", "Nothing to share yet - Matter starts when a WLED device is added");
    return;
  }
  storeProductName();
  mNodeReady = createMatterNode(onMatterAttribute, onMatterIdentify);
}

static bool startMatter(const BridgeConfig& config) {
  if (mStarted) return true;
  matterSetup(config);
  if (!mNodeReady) return false;

  reserveEndpointIds();
  esp_err_t err = esp_matter::start(onMatterEvent);
  if (err != ESP_OK) {
    ESP_LOGE("Matter", "esp_matter::start failed (0x%x)", err);
    return false;
  }
  mStartedAtMs = millis();
  mStarted = true;

  char code[13];
  matterGetPairingCode(code, sizeof(code));
  ESP_LOGI("Matter", "Stack started, pairing code: %s", code);
  return true;
}

// ── Slots ────────────────────────────────────────────────────────────────────

static MatterSlot makeSlot(MatterSlotKind kind, uint8_t light, uint8_t wledId,
                           uint16_t endpointId, const char* name) {
  MatterSlot slot = {kind, light, wledId, endpointId, {}};
  strlcpy(slot.name, name, sizeof(slot.name));
  return slot;
}

static uint8_t listWantedSlots(const BridgeConfig& config, MatterSlot* wanted) {
  uint8_t count = 0;
  for (uint8_t i = 0; i < config.lightCount && count < MATTER_SLOTS; i++) {
    const LightConfig& light = config.lights[i];
    if (light.shareLamp) wanted[count++] = makeSlot(SLOT_LAMP, i, 0, light.endpointId, light.name);
  }
  for (uint8_t i = 0; i < config.partCount && count < MATTER_SLOTS; i++) {
    const SharedPart& part = config.parts[i];
    wanted[count++] = makeSlot(part.kind == PART_PRESET ? SLOT_PRESET : SLOT_SEGMENT, part.light,
                               part.wledId, part.endpointId, part.name);
  }
  return count;
}

static int findSlot(const MatterSlot* slots, uint8_t count, const MatterSlot& wanted) {
  for (uint8_t i = 0; i < count; i++) {
    if (slots[i].kind == wanted.kind && slots[i].endpointId == wanted.endpointId) return i;
  }
  return -1;
}

static void setSlot(uint8_t index, const MatterSlot& slot, bool isNew) {
  portENTER_CRITICAL(&mSlotMux);
  mSlots[index] = slot;
  if (isNew) {
    mInboxes[index].reset();
    mPresets[index] = {};
  }
  portEXIT_CRITICAL(&mSlotMux);
}

static void updateSlot(uint8_t index, const MatterSlot& wanted) {
  bool renamed = strcmp(mSlots[index].name, wanted.name) != 0;
  setSlot(index, wanted, false);
  if (!renamed) return;
  char label[33];
  strlcpy(label, wanted.name, sizeof(label));
  updateAttribute(wanted.endpointId, MATTER_CL_BDBI, MATTER_AT_NODE_LABEL,
                  esp_matter_char_str(label, strlen(label)));
}

static bool addSlot(const MatterSlot& wanted, const BridgeConfig& config) {
  for (uint8_t i = 0; i < MATTER_SLOTS; i++) {
    if (mSlots[i].kind != SLOT_FREE) continue;
    if (esp_get_free_heap_size() < MIN_FREE_HEAP) {
      ESP_LOGE("Matter", "Not enough memory left to share '%s'", wanted.name);
      return false;
    }
    if (!createSlotEndpoint(wanted, config.lights[wanted.light])) return false;
    setSlot(i, wanted, true);
    return true;
  }
  return false;
}

void matterConfigure(const BridgeConfig& config) {
  if (!mStarted && !sharesAnything(config)) return;
  if (!startMatter(config)) return;

  MatterSlot wanted[MATTER_SLOTS];
  uint8_t wantedCount = listWantedSlots(config, wanted);

  // Hold the stack during all changes, so a controller never sees half of them
  // and concludes that a device was removed
  esp_matter::lock::ScopedChipStackLock lock(portMAX_DELAY);
  for (uint8_t i = 0; i < MATTER_SLOTS; i++) {
    if (mSlots[i].kind == SLOT_FREE || findSlot(wanted, wantedCount, mSlots[i]) >= 0) continue;
    uint16_t endpointId = mSlots[i].endpointId;
    ESP_LOGI("Matter", "'%s' is no longer shared", mSlots[i].name);
    setSlot(i, MatterSlot{}, true);
    removeSlotEndpoint(endpointId);
  }
  uint8_t notShared = 0;
  for (uint8_t i = 0; i < wantedCount; i++) {
    int existing = findSlot(mSlots, MATTER_SLOTS, wanted[i]);
    if (existing >= 0) updateSlot(existing, wanted[i]);
    else if (!addSlot(wanted[i], config)) notShared++;
  }
  mNotShared = notShared;

  ESP_LOGI("Matter", "%u of %u devices shared, %u bytes of memory free",
           wantedCount - notShared, wantedCount,
           static_cast<unsigned>(esp_get_free_heap_size()));
}

// ── Factory reset ────────────────────────────────────────────────────────────

static void eraseMatterStorage() {
  static const char * const NAMESPACES[] = {
    "chip-config",
    "chip-counters",
    "chip-factory",
    "CHIP_KVS",
    "esp_matter_kvs",
    "node",
    "mtwled_epmap",  // endpoint IDs of firmware up to 0.1.0
  };
  ESP_LOGI("Matter", "Factory reset - erasing Matter NVS namespaces");
  for (const char *name : NAMESPACES) {
    nvs_handle_t handle;
    if (nvs_open(name, NVS_READWRITE, &handle) != ESP_OK) continue;
    nvs_erase_all(handle);
    nvs_commit(handle);
    nvs_close(handle);
  }
}

void matterFactoryReset() {
  mFactoryResetPending = true;
}

void matterLoop() {
  if (mFactoryResetPending) {
    eraseMatterStorage();
    esp_restart();
  }
  if (mStarted && !mAcceptCommands && millis() - mStartedAtMs >= STARTUP_IGNORE_MS) {
    mAcceptCommands = true;
  }
  if (mStarted) matterHomesUpdate();
}

bool matterIsStarted() {
  return mStarted;
}

uint8_t matterNotSharedCount() {
  return mNotShared;
}

// ── Commands from the smart home app ─────────────────────────────────────────

const MatterSlot& matterSlot(uint8_t slot) {
  return mSlots[slot];
}

bool matterHasPending(uint8_t slot) {
  portENTER_CRITICAL(&mSlotMux);
  bool pending = mSlots[slot].kind == SLOT_PRESET ? mPresets[slot].dirty
                                                  : mInboxes[slot].hasPending();
  portEXIT_CRITICAL(&mSlotMux);
  return pending;
}

bool matterTakeLightCommand(uint8_t slot, bool instantOn, LightCommand& command) {
  // Converting colors is too slow for a critical section, so work on a copy.
  // If a change arrives meanwhile, leave everything for the next call.
  portENTER_CRITICAL(&mSlotMux);
  LightInbox inbox = mInboxes[slot];
  portEXIT_CRITICAL(&mSlotMux);

  bool ready = inbox.take(millis(), instantOn, command);

  portENTER_CRITICAL(&mSlotMux);
  bool untouched = mInboxes[slot].changeCount() == inbox.changeCount();
  if (untouched) mInboxes[slot] = inbox;
  portEXIT_CRITICAL(&mSlotMux);
  return ready && untouched;
}

bool matterTakePresetCommand(uint8_t light, uint8_t& preset, bool& on) {
  int best = -1;
  bool settled = true;
  portENTER_CRITICAL(&mSlotMux);
  uint32_t now = millis();
  for (uint8_t i = 0; i < MATTER_SLOTS; i++) {
    const PresetSwitch& candidate = mPresets[i];
    if (mSlots[i].kind != SLOT_PRESET || mSlots[i].light != light || !candidate.dirty) continue;
    if (now - candidate.changedMs < PRESET_SETTLE_MS) settled = false;
    // Any "on" wins from any "off", and the latest wins from the others
    if (best < 0 || (candidate.on && !mPresets[best].on) ||
        (candidate.on == mPresets[best].on && candidate.order > mPresets[best].order)) {
      best = i;
    }
  }
  bool ready = best >= 0 && settled;
  if (ready) {
    preset = mSlots[best].wledId;
    on = mPresets[best].on;
    for (uint8_t i = 0; i < MATTER_SLOTS; i++) {
      if (mSlots[i].kind == SLOT_PRESET && mSlots[i].light == light) mPresets[i].dirty = false;
    }
  }
  portEXIT_CRITICAL(&mSlotMux);
  return ready;
}

// ── Reports to the smart home app ────────────────────────────────────────────

static void reportColor(uint16_t endpointId, const LightView& view) {
  // Matter doesn't know about white LEDs, only about the resulting color
  uint8_t r = min(255, view.color.r + view.color.w);
  uint8_t g = min(255, view.color.g + view.color.w);
  uint8_t b = min(255, view.color.b + view.color.w);
  if (view.mirek != 0) mirekToRGB(view.mirek, r, g, b);

  uint8_t hue, saturation;
  uint16_t x, y;
  rgbToMatterHS(r, g, b, hue, saturation);
  rgbToXY(r, g, b, x, y);
  uint8_t mode = view.mirek != 0 ? MATTER_CM_TEMP : MATTER_CM_HS;

  const uint32_t cluster = MATTER_CL_COLOR_CTRL;
  updateAttribute(endpointId, cluster, MATTER_AT_CURRENT_HUE, esp_matter_uint8(hue));
  updateAttribute(endpointId, cluster, MATTER_AT_CURRENT_SAT, esp_matter_uint8(saturation));
  updateAttribute(endpointId, cluster, MATTER_AT_CURRENT_X, esp_matter_uint16(x));
  updateAttribute(endpointId, cluster, MATTER_AT_CURRENT_Y, esp_matter_uint16(y));
  if (view.mirek != 0) {
    updateAttribute(endpointId, cluster, MATTER_AT_COLOR_TEMP, esp_matter_uint16(view.mirek));
  }
  updateAttribute(endpointId, cluster, MATTER_AT_COLOR_MODE, esp_matter_enum8(mode));
  updateAttribute(endpointId, cluster, MATTER_AT_ENH_COLOR_MODE, esp_matter_enum8(mode));
}

void matterReportLight(uint8_t slot, const LightView& view, bool withColor) {
  uint16_t endpointId = mSlots[slot].endpointId;

  // Remember what WLED is doing, so that a later "on" command that carries no
  // level restores the right brightness
  portENTER_CRITICAL(&mSlotMux);
  mInboxes[slot].adopt(view.on, view.level);
  portEXIT_CRITICAL(&mSlotMux);

  // attribute::update() takes the CHIP stack lock itself
  updateAttribute(endpointId, MATTER_CL_LEVEL_CTRL, MATTER_AT_CURRENT_LEVEL,
                  esp_matter_nullable_uint8(view.level));
  updateAttribute(endpointId, MATTER_CL_ON_OFF, MATTER_AT_ON_OFF, esp_matter_bool(view.on));
  if (withColor) reportColor(endpointId, view);

  ESP_LOGI("Matter", "WLED -> '%s': %s, level %u%s", mSlots[slot].name, view.on ? "on" : "off",
           view.level, withColor ? ", new color" : "");
}

void matterReportPresets(uint8_t light, bool powerOn, int preset, int playlist) {
  for (uint8_t i = 0; i < MATTER_SLOTS; i++) {
    if (mSlots[i].kind != SLOT_PRESET || mSlots[i].light != light) continue;
    PresetSwitch& state = mPresets[i];
    bool active = powerOn && (mSlots[i].wledId == preset || mSlots[i].wledId == playlist);

    portENTER_CRITICAL(&mSlotMux);
    bool change = !state.dirty && (state.on != active || !state.synced);
    if (change) {
      state.on = active;
      state.synced = true;
    }
    portEXIT_CRITICAL(&mSlotMux);

    if (!change) continue;
    updateAttribute(mSlots[i].endpointId, MATTER_CL_ON_OFF, MATTER_AT_ON_OFF,
                    esp_matter_bool(active));
    ESP_LOGI("Matter", "Preset '%s' is %s", mSlots[i].name, active ? "active" : "inactive");
  }
}

void matterReportReachable(uint8_t slot, bool reachable) {
  updateAttribute(mSlots[slot].endpointId, MATTER_CL_BDBI, MATTER_AT_REACHABLE,
                  esp_matter_bool(reachable));
  ESP_LOGI("Matter", "'%s' is %s", mSlots[slot].name, reachable ? "reachable" : "not reachable");
}

// ── Pairing ──────────────────────────────────────────────────────────────────

void matterGetPairingCode(char* out, size_t outLen) {
  buildManualCode(MATTER_DEFAULT_PASSCODE, MATTER_DEFAULT_DISCRIMINATOR, out, outLen);
}

void matterGetQRPayload(char* out, size_t outLen) {
  buildQRPayload(MATTER_DEFAULT_PASSCODE, MATTER_DEFAULT_DISCRIMINATOR, out, outLen);
}
