#include "check.h"
#include "log_ring.h"

#include <string>

static std::string readAll(const LogRing& ring, LogRing::Reader reader) {
  std::string text;
  char piece[1000];
  while (size_t length = ring.read(reader, piece, sizeof(piece))) text.append(piece, length);
  return text;
}

static void writeText(LogRing& ring, const std::string& text) {
  ring.write(text.data(), text.size());
}

static std::string numberedLines(int count) {
  std::string text;
  for (int i = 0; i < count; i++) text += "line " + std::to_string(i) + "\n";
  return text;
}

static void returnsTheWholeLogInPieces() {
  static LogRing ring;
  CHECK(readAll(ring, ring.startReading()).empty());
  std::string text = numberedLines(1000);
  writeText(ring, text);
  CHECK(readAll(ring, ring.startReading()) == text);
}

static void keepsTheNewestTextWhenFull() {
  static LogRing ring;
  std::string text = numberedLines(10000);
  writeText(ring, text);
  CHECK(readAll(ring, ring.startReading()) == text.substr(text.size() - LogRing::SIZE));
}

static void leavesOutLinesAddedWhileReading() {
  static LogRing ring;
  writeText(ring, "before");
  LogRing::Reader reader = ring.startReading();
  char piece[3];
  CHECK(ring.read(reader, piece, sizeof(piece)) == 3);
  writeText(ring, "after");
  CHECK(readAll(ring, reader) == "ore");
}

static void skipsTextOverwrittenWhileReading() {
  static LogRing ring;
  writeText(ring, std::string(LogRing::SIZE - 4, 'a') + "tail");
  LogRing::Reader reader = ring.startReading();
  writeText(ring, std::string(LogRing::SIZE - 4, 'b'));
  CHECK(readAll(ring, reader) == "tail");
  writeText(ring, std::string(LogRing::SIZE, 'c'));
  CHECK(readAll(ring, reader).empty());
}

static void stopsReadingAfterClear() {
  static LogRing ring;
  writeText(ring, "old");
  LogRing::Reader reader = ring.startReading();
  ring.clear();
  writeText(ring, "new");
  CHECK(readAll(ring, reader).empty());
  CHECK(readAll(ring, ring.startReading()) == "new");
}

void testLogRing() {
  returnsTheWholeLogInPieces();
  keepsTheNewestTextWhenFull();
  leavesOutLinesAddedWhileReading();
  skipsTextOverwrittenWhileReading();
  stopsReadingAfterClear();
}
