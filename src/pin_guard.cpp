/*
 * Matter WiFi WLED Bridge - PIN Guard Implementation
 */

#include "pin_guard.h"

#include <string.h>

bool isValidPin(const char* pin) {
  size_t length = strlen(pin);
  return length >= PIN_MIN_LENGTH && length <= PIN_MAX_LENGTH &&
         strspn(pin, "0123456789") == length;
}

PinGuard::Result PinGuard::check(const char* expected, const char* entered, uint32_t now) {
  if (entered[0] == '\0') return MISSING;
  if (mWrong >= MAX_WRONG) {
    if (now - mBlockedAt < BLOCK_MS) return BLOCKED;
    mWrong = 0;
  }
  if (strcmp(expected, entered) == 0) {
    mWrong = 0;
    return ACCEPTED;
  }
  if (++mWrong == MAX_WRONG) mBlockedAt = now;
  return WRONG;
}
