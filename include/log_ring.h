/*
 * Matter WiFi WLED Bridge - Log Ring
 *
 * Fixed-size text buffer that keeps the newest bytes. It can be read in small
 * pieces while new lines keep coming in, so nobody needs a copy of the whole
 * log. Not thread-safe: log_buffer.cpp holds the lock.
 */

#pragma once

#include <stddef.h>
#include <stdint.h>

class LogRing {
public:
  // A power of two, so positions stay correct when the 32-bit counter wraps
  static constexpr uint32_t SIZE = 16384;

  // Where a reader is, and where it stops. Lines added later are left out,
  // otherwise a busy log would never end.
  struct Reader {
    uint32_t next;
    uint32_t end;
  };

  void write(const char* data, size_t length);
  void clear();
  Reader startReading() const;

  // Copies the next piece and returns its length, 0 at the end. Text that was
  // overwritten since the previous piece is skipped.
  size_t read(Reader& reader, char* out, size_t maxLength) const;

private:
  char mText[SIZE] = {};
  uint32_t mEnd = 0;     // bytes ever written
  uint32_t mStored = 0;  // bytes still available, at most SIZE
};
