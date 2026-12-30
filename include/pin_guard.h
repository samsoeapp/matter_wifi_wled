/*
 * Matter WiFi WLED Bridge - PIN Guard
 *
 * Checks the PIN of the settings and slows down guessing. Has no hardware
 * dependencies.
 */

#pragma once

#include <stdint.h>

static const uint8_t PIN_MIN_LENGTH = 4;
static const uint8_t PIN_MAX_LENGTH = 8;

// Digits only, of a usable length
bool isValidPin(const char* pin);

class PinGuard {
public:
  enum Result : uint8_t { ACCEPTED, MISSING, WRONG, BLOCKED };

  static constexpr uint8_t MAX_WRONG = 5;           // in a row
  static constexpr uint32_t BLOCK_MS = 60 * 1000;

  // While blocked even the right PIN is refused, or guessing could go on
  Result check(const char* expected, const char* entered, uint32_t now);

private:
  uint8_t  mWrong = 0;
  uint32_t mBlockedAt = 0;
};
