/*
 * Matter WiFi WLED Bridge - Paired Smart Home Apps, Implementation
 */

#include "matter_homes.h"

#include <Arduino.h>
#include <app/InteractionModelEngine.h>
#include <app/server/Server.h>
#include <esp_matter.h>

using chip::app::InteractionModelEngine;
using chip::app::ReadHandler;

static const uint32_t UPDATE_INTERVAL_MS = 2000;
static const uint16_t PAIRING_WINDOW_S = 15 * 60;  // the longest that Matter allows

// Vendor IDs from the Matter ledger of the Connectivity Standards Alliance
static const uint16_t APPLE_HOME = 0x1349;
static const uint16_t APPLE_KEYCHAIN = 0x1384;

static portMUX_TYPE sMux = portMUX_INITIALIZER_UNLOCKED;
static MatterHomes sHomes = {};
static volatile bool sOpenRequested = false;

const char* homeAppName(uint16_t vendorId) {
  switch (vendorId) {
    case APPLE_HOME:     return "Apple Home";
    case APPLE_KEYCHAIN: return "Apple Keychain";
    case 0x6006:         return "Google Home";
    case 0x1217:         return "Amazon Alexa";
    case 0x10E1:         return "SmartThings";
    case 0x134B:         return "Home Assistant";
    default:             return "Smart home app";
  }
}

bool homeAppStaysConnected(uint16_t vendorId) {
  return vendorId != APPLE_KEYCHAIN;
}

static MatterHomes readHomes() {
  MatterHomes result = {};
  chip::Server& server = chip::Server::GetInstance();
  for (const chip::FabricInfo& fabric : server.GetFabricTable()) {
    if (result.count == MAX_HOMES) break;
    MatterHome& home = result.homes[result.count++];
    home.vendorId = static_cast<uint16_t>(fabric.GetVendorId());
    chip::CharSpan label = fabric.GetFabricLabel();
    strlcpy(home.label, label.data(), min(label.size() + 1, sizeof(home.label)));
    home.connected = InteractionModelEngine::GetInstance()->GetNumActiveReadHandlers(
                         ReadHandler::InteractionType::Subscribe, fabric.GetFabricIndex()) > 0;
  }
  result.pairingOpen = server.GetCommissioningWindowManager().IsCommissioningWindowOpen();
  return result;
}

static void openPairing() {
  chip::CommissioningWindowManager& manager =
      chip::Server::GetInstance().GetCommissioningWindowManager();
  if (manager.IsCommissioningWindowOpen()) return;
  CHIP_ERROR err = manager.OpenBasicCommissioningWindow(
      chip::System::Clock::Seconds32(PAIRING_WINDOW_S),
      chip::CommissioningWindowAdvertisement::kDnssdOnly);
  if (err != CHIP_NO_ERROR) {
    ESP_LOGE("Matter", "Can't start pairing: %" CHIP_ERROR_FORMAT, err.Format());
  } else {
    ESP_LOGI("Matter", "Open for pairing during %u minutes", PAIRING_WINDOW_S / 60);
  }
}

void matterHomesUpdate() {
  static uint32_t lastUpdateMs = 0;
  if (!sOpenRequested && lastUpdateMs != 0 && millis() - lastUpdateMs < UPDATE_INTERVAL_MS) return;
  lastUpdateMs = millis();

  MatterHomes current;
  {
    esp_matter::lock::ScopedChipStackLock lock(portMAX_DELAY);
    if (sOpenRequested) {
      sOpenRequested = false;
      openPairing();
    }
    current = readHomes();
  }
  portENTER_CRITICAL(&sMux);
  sHomes = current;
  portEXIT_CRITICAL(&sMux);
}

MatterHomes matterHomes() {
  portENTER_CRITICAL(&sMux);
  MatterHomes copy = sHomes;
  portEXIT_CRITICAL(&sMux);
  return copy;
}

void matterOpenPairing() {
  sOpenRequested = true;
}
