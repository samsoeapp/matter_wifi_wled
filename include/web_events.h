/*
 * Matter WiFi WLED Bridge - Live Updates to the Web Page
 */

#pragma once

#include <esp_http_server.h>

// GET /api/events - a stream of status and light changes
esp_err_t handleEvents(httpd_req_t *req);

// Send what changed. Call from the main loop.
void webEventsLoop();

// To set as close_fn of the server
void onWebSessionClosed(httpd_handle_t server, int socket);
