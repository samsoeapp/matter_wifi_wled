/*
 * Matter WiFi WLED Bridge - Live Updates from WLED
 *
 * WLED announces every change to its WebSocket clients. A WledLiveLink listens
 * to one device and only tells *that* something changed; the caller then reads
 * the state as usual. That needs no buffer for the announcement itself, which
 * can be many KB.
 *
 * Nothing in here blocks, apart from looking up a hostname when connecting.
 */

#pragma once

#include "websocket_frames.h"

#include <stdint.h>

class WledLiveLink {
public:
  void connect(const char* host, uint16_t port, uint32_t nowMs);
  void close();

  // Handle network traffic. Returns true when WLED announced a change.
  bool poll(uint32_t nowMs);

  bool isOpen() const { return stage == OPEN; }
  bool isIdle() const { return stage == IDLE; }

private:
  enum Stage : uint8_t { IDLE, CONNECTING, HANDSHAKE, OPEN };

  Stage    stage = IDLE;
  int      sock = -1;
  uint32_t stageStartMs = 0;
  uint32_t lastReceivedMs = 0;
  uint32_t lastHeartbeatMs = 0;
  uint8_t  handshakeMatched = 0;   // bytes seen of the empty line that ends it
  uint8_t  statusLength = 0;
  char     statusLine[13] = {};    // "HTTP/1.1 101"
  char     hostHeader[72] = {};
  WebSocketFrameScanner scanner;

  void enter(Stage next, uint32_t nowMs);
  bool sendUpgradeRequest();
  bool sendFrame(uint8_t opcode, const char* text);
  size_t readHandshake(const uint8_t* data, size_t length, uint32_t nowMs);
  bool readFrames(const uint8_t* data, size_t length);
  bool receive(uint32_t nowMs);
  void checkConnected(uint32_t nowMs);
};
