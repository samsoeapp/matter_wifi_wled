/*
 * Matter WiFi WLED Bridge - WiFi Manager Implementation
 */

#include "wifi_manager.h"
#include "matter_manager.h"

#include <DNSServer.h>
#include <Preferences.h>
#include <WiFi.h>
#include <esp_netif.h>

static const char* const NVS_NAMESPACE = "mtwled_wifi";
static const uint32_t CONNECT_TIMEOUT_MS = 15000;

// After a power cut the router often starts slower than the bridge. Once Matter
// runs, WiFi can't switch to a hotspot. A restart takes care of both.
static const uint32_t HOTSPOT_RETRY_MS = 3 * 60 * 1000;
static const uint32_t OUTAGE_RESTART_MS = 5 * 60 * 1000;

static DNSServer sDnsServer;  // sends every address to the setup page
static bool sSetupMode = false;
static String sNetworkName;
static String sPassword;

// Once Matter starts, it takes ownership of the WiFi esp_netif interface.
// Arduino's WiFi.status() may then report WIFI_MODE_NULL (state 254) although
// the bridge is connected, so ask esp_netif.
static bool readStationIp(esp_ip4_addr_t& ip) {
  esp_netif_t *station = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
  esp_netif_ip_info_t info;
  if (!station || esp_netif_get_ip_info(station, &info) != ESP_OK) return false;
  ip = info.ip;
  return ip.addr != 0;
}

bool isWiFiConnected() {
  if (!matterIsStarted()) return WiFi.status() == WL_CONNECTED;
  esp_ip4_addr_t ip;
  return readStationIp(ip);
}

String wifiIpAddress() {
  if (!matterIsStarted()) return WiFi.localIP().toString();
  esp_ip4_addr_t ip;
  if (!readStationIp(ip)) return String("0.0.0.0");
  char text[16];
  esp_ip4addr_ntoa(&ip, text, sizeof(text));
  return String(text);
}

String wifiNetworkName() {
  return sNetworkName;
}

bool wifiInSetupMode() {
  return sSetupMode;
}

// ── Credentials ──────────────────────────────────────────────────────────────

static void loadCredentials() {
  Preferences p;
  if (!p.begin(NVS_NAMESPACE, false)) {
    ESP_LOGW("WiFi", "Can't read the stored network");
    return;
  }
  sNetworkName = p.getString("ssid", "");
  sPassword = p.getString("pass", "");
  p.end();
}

const char* saveWifiCredentials(const char* name, const char* password) {
  size_t nameLength = strlen(name);
  size_t passwordLength = strlen(password);
  if (nameLength == 0 || nameLength > 32) return "Enter the name of your WiFi network";
  if (passwordLength != 0 && (passwordLength < 8 || passwordLength > 63)) {
    return "A WiFi password has 8 to 63 characters";
  }
  Preferences p;
  if (!p.begin(NVS_NAMESPACE, false)) return "The bridge can't store the network";
  p.putString("ssid", name);
  p.putString("pass", password);
  p.end();
  return nullptr;
}

void eraseWifiCredentials() {
  Preferences p;
  if (!p.begin(NVS_NAMESPACE, false)) return;
  p.clear();
  p.end();
}

// ── Connecting ───────────────────────────────────────────────────────────────

static bool connectToStoredNetwork() {
  if (sNetworkName.length() == 0) return false;

  // Station only: a hotspot at the same time conflicts with Matter's WiFi
  // driver and mDNS binding
  ESP_LOGI("WiFi", "Connecting to %s", sNetworkName.c_str());
  WiFi.mode(WIFI_STA);
  WiFi.begin(sNetworkName.c_str(), sPassword.c_str());
  uint32_t start = millis();
  while (WiFi.status() != WL_CONNECTED) {
    if (millis() - start >= CONNECT_TIMEOUT_MS) return false;
    delay(500);
  }
  return true;
}

static void startHotspot() {
  WiFi.mode(WIFI_AP);
  WiFi.softAP(HOTSPOT_NAME, HOTSPOT_PASSWORD);
  sDnsServer.start(53, "*", WiFi.softAPIP());
  sSetupMode = true;
  ESP_LOGW("WiFi", "Not connected, opened the hotspot %s", HOTSPOT_NAME);
}

void wifiSetup() {
  loadCredentials();
  if (!connectToStoredNetwork()) {
    startHotspot();
    return;
  }
  ESP_LOGI("WiFi", "Connected as %s", wifiIpAddress().c_str());
}

void wifiLoop() {
  static uint32_t lastFineMs = 0;
  uint32_t now = millis();

  if (sSetupMode) {
    sDnsServer.processNextRequest();
    // Don't interrupt somebody who is using the setup page
    if (sNetworkName.length() == 0 || WiFi.softAPgetStationNum() > 0) lastFineMs = now;
  } else if (isWiFiConnected()) {
    lastFineMs = now;
  }

  if (now - lastFineMs < (sSetupMode ? HOTSPOT_RETRY_MS : OUTAGE_RESTART_MS)) return;
  ESP_LOGW("WiFi", "Restarting to try the network again");
  ESP.restart();
}
