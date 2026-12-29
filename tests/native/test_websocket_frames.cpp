#include "check.h"
#include "websocket_frames.h"

#include <algorithm>
#include <vector>

// However the network cuts up the stream, the same frames come out
static void findsFramesInPiecesOfAnySize() {
  std::vector<uint8_t> stream = {0x81, 4, 'p', 'o', 'n', 'g', 0x81, 126, 0x10, 0x00};
  stream.insert(stream.end(), 4096, 'x');
  stream.insert(stream.end(), {0x89, 0, 0x88, 0});

  for (size_t piece : {1u, 3u, 512u, 5000u}) {
    WebSocketFrameScanner scanner;
    std::vector<WebSocketFrameScanner::Frame> frames;
    for (size_t start = 0; start < stream.size(); start += piece) {
      size_t length = std::min(piece, stream.size() - start);
      const uint8_t* data = &stream[start];
      while (length > 0) {
        WebSocketFrameScanner::Frame frame;
        bool complete;
        size_t used = scanner.scan(data, length, frame, complete);
        data += used;
        length -= used;
        if (complete) frames.push_back(frame);
      }
    }
    CHECK(frames.size() == 4);
    if (frames.size() != 4) return;
    CHECK(frames[0].opcode == WS_OP_TEXT && frames[0].length == 4);
    CHECK(frames[1].opcode == WS_OP_TEXT && frames[1].length == 4096);
    CHECK(frames[2].opcode == WS_OP_PING);
    CHECK(frames[3].opcode == WS_OP_CLOSE);
  }
}

void testWebSocketFrames() {
  findsFramesInPiecesOfAnySize();
}
