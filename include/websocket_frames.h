/*
 * Matter WiFi WLED Bridge - WebSocket Frame Scanner
 *
 * Finds the frames in the byte stream of a WebSocket server without storing
 * their contents, however large they are.
 */

#pragma once

#include <stddef.h>
#include <stdint.h>

enum WebSocketOpcode : uint8_t {
  WS_OP_TEXT   = 0x1,
  WS_OP_BINARY = 0x2,
  WS_OP_CLOSE  = 0x8,
  WS_OP_PING   = 0x9,
  WS_OP_PONG   = 0xA,
};

class WebSocketFrameScanner {
public:
  struct Frame {
    uint8_t  opcode;
    uint64_t length;
  };

  void reset() { *this = {}; }

  // Consume bytes until a frame is complete or the data runs out. Returns the
  // number of bytes consumed; `complete` tells whether `frame` was filled.
  size_t scan(const uint8_t* data, size_t length, Frame& frame, bool& complete);

private:
  uint8_t  header[10] = {};
  uint8_t  headerLength = 0;
  bool     inPayload = false;
  uint64_t payloadLength = 0;
  uint64_t payloadLeft = 0;

  bool headerComplete();
};
