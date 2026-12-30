/*
 * Matter WiFi WLED Bridge - Main Entry Point
 *
 * ESP32-S3 firmware that:
 * 1. Provides a captive portal for WiFi setup
 * 2. Hosts a web UI for configuring WLED devices as Matter lights
 * 3. Presents WLED devices, or only some of their segments and presets, as
 *    Matter devices (compatible with Apple Home, Google Home, Amazon Alexa)
 * 4. Sends color/brightness commands to WLED devices via their JSON API
 * 5. Follows the WLED devices so that changes made there show up in Matter
 *
 * Architecture:
 *   Apple Home / Google Home / Alexa
 *       |
 *   (Matter over WiFi)
 *       |
 *   ESP32-S3 --(HTTP JSON API)--> WLED devices
 *       |
 *   Web config UI
 *   for WLED device setup
 */

#include <Arduino.h>
#include <ArduinoOTA.h>
#include "config_store.h"
#include "wled_output.h"
#include "web_ui.h"
#include "matter_manager.h"
#include "wled_discovery.h"
#include "log_buffer.h"
#include "bridge_settings.h"
#include "wifi_manager.h"

// How often to check for commands to send and devices to read
static const unsigned long WLED_UPDATE_INTERVAL_MS = 20;
static unsigned long lastWledUpdate = 0;

// The configuration in use. Changes made in the web page are taken over by
// applyConfiguration(), without a restart.
static BridgeConfig activeConfig;
static uint32_t activeRevision = 0;

void setup() {
  Serial.begin(115200);
  logBufferInit();
  bridgeSettingsSetup();
  delay(1000);

  ESP_LOGI("Main", "=== Matter WiFi WLED Bridge ===");
  ESP_LOGI("Main", "Firmware v%s", FIRMWARE_VERSION);

  // 1. Load configuration from NVS
  configStore.begin();
  ESP_LOGI("Main", "Loaded %d light(s) from config", configStore.getLightCount());

  // 2. Init Matter node (must be before WiFi for some SDK paths)
  configStore.copyTo(activeConfig);
  matterSetup(activeConfig);

  // 3. Start WiFi + Web UI. Matter itself starts from the loop, once WiFi is up.
  wifiSetup();
  webSetup();

  // 3b. Setup ArduinoOTA for network-based firmware upload from PlatformIO
  //     Disable ArduinoOTA's built-in mDNS — it conflicts with CHIP's minimal
  //     mDNS (both try to bind UDP port 5353).  OTA still works by IP address.
  ArduinoOTA.setHostname("matterwled");
  ArduinoOTA.setMdnsEnabled(false);
  ArduinoOTA.onStart([]() {
    ESP_LOGI("OTA", "OTA update starting...");
    wledOutput.stop();  // Stop WLED output during OTA
  });
  ArduinoOTA.onEnd([]() {
    ESP_LOGI("OTA", "OTA update complete, rebooting...");
  });
  ArduinoOTA.onError([](ota_error_t error) {
    ESP_LOGE("OTA", "OTA error: %u", error);
  });
  ArduinoOTA.begin();
}

static void applyConfiguration() {
  uint32_t revision = configStore.getRevision();
  if (revision == activeRevision || !isWiFiConnected()) return;

  wledOutput.stop();  // it uses activeConfig
  configStore.copyTo(activeConfig);
  activeRevision = revision;
  matterConfigure(activeConfig);
  wledDiscoveryInit();
  wledOutput.configure(activeConfig);
}

void loop() {
  wifiLoop();
  webLoop();

  // Handle OTA updates
  ArduinoOTA.handle();

  matterLoop();
  applyConfiguration();

  // Exchange state with the WLED devices at a fixed rate
  unsigned long now = millis();
  if (now - lastWledUpdate >= WLED_UPDATE_INTERVAL_MS) {
    lastWledUpdate = now;
    wledOutput.update();
  }

  // Without a pause this loop keeps its processor core fully busy
  delay(1);
}
