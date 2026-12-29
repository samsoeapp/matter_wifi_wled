/*
 * Matter WiFi WLED Bridge - WebSocket Frame Scanner Implementation
 */

#include "websocket_frames.h"

// Servers never mask their frames, so the header is 2, 4 or 10 bytes (RFC 6455)
bool WebSocketFrameScanner::headerComplete() {
  if (headerLength < 2) return false;
  uint8_t shortLength = header[1] & 0x7F;
  uint8_t extraBytes = shortLength == 127 ? 8 : shortLength == 126 ? 2 : 0;
  if (headerLength < 2 + extraBytes) return false;

  payloadLength = extraBytes == 0 ? shortLength : 0;
  for (uint8_t i = 0; i < extraBytes; i++) payloadLength = (payloadLength << 8) | header[2 + i];
  return true;
}

size_t WebSocketFrameScanner::scan(const uint8_t* data, size_t length, Frame& frame,
                                   bool& complete) {
  complete = false;
  size_t used = 0;
  while (!inPayload && used < length) {
    header[headerLength++] = data[used++];
    if (headerComplete()) {
      inPayload = true;
      payloadLeft = payloadLength;
    }
  }
  if (!inPayload) return used;

  size_t skipped = payloadLeft < length - used ? static_cast<size_t>(payloadLeft) : length - used;
  payloadLeft -= skipped;
  used += skipped;
  if (payloadLeft == 0) {
    frame = {static_cast<uint8_t>(header[0] & 0x0F), payloadLength};
    complete = true;
    inPayload = false;
    headerLength = 0;
  }
  return used;
}
