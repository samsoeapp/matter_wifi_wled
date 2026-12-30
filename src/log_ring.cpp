/*
 * Matter WiFi WLED Bridge - Log Ring
 */

#include "log_ring.h"

void LogRing::write(const char* data, size_t length) {
  for (size_t i = 0; i < length; i++) {
    mText[mEnd++ % SIZE] = data[i];
    if (mStored < SIZE) mStored++;
  }
}

void LogRing::clear() {
  mStored = 0;
}

LogRing::Reader LogRing::startReading() const {
  return {mEnd - mStored, mEnd};
}

size_t LogRing::read(Reader& reader, char* out, size_t maxLength) const {
  // Counted back from the newest byte, which also works after the counter wraps
  uint32_t behind = mEnd - reader.next;
  uint32_t newer = mEnd - reader.end;
  if (behind > mStored) behind = mStored;
  if (behind <= newer) return 0;

  size_t length = behind - newer;
  if (length > maxLength) length = maxLength;
  uint32_t start = mEnd - behind;
  for (size_t i = 0; i < length; i++) out[i] = mText[(start + i) % SIZE];
  reader.next = start + length;
  return length;
}
