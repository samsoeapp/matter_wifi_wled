/*
 * Matter WiFi WLED Bridge - Web UI
 *
 * The web page and the REST API behind it.
 */

#pragma once

// Call once from setup(), after WiFi started
void webSetup();

// Call from the main loop
void webLoop();
