/*
 * Matter WiFi WLED Bridge - WiFi Manager
 *
 * Connects to the stored network. Without one, or when it can't be reached,
 * the bridge opens a hotspot with a setup page instead.
 */

#pragma once

#include <Arduino.h>

static const char* const HOTSPOT_NAME = "MatterWLED-Setup";
static const char* const HOTSPOT_PASSWORD = "00000000";  // WiFi needs at least 8 characters

void wifiSetup();
void wifiLoop();

// Also right after Matter took over the network interface, when Arduino's
// WiFi.status() reports that it is disconnected.
bool isWiFiConnected();

// True while the hotspot is on
bool wifiInSetupMode();

String wifiNetworkName();
String wifiIpAddress();

// Used after the next restart. Returns a message for the user on a problem.
const char* saveWifiCredentials(const char* name, const char* password);
void eraseWifiCredentials();
