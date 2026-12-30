#include "check.h"
#include "pin_guard.h"

static void acceptsOnlyDigitsOfAUsableLength() {
  CHECK(isValidPin("0000"));
  CHECK(isValidPin("12345678"));
  CHECK(!isValidPin(""));
  CHECK(!isValidPin("123"));
  CHECK(!isValidPin("123456789"));
  CHECK(!isValidPin("12a4"));
}

static void blocksAfterTooManyWrongPins() {
  PinGuard guard;
  uint32_t now = 0xFFFFFF00;  // also right when the clock wraps around
  for (int i = 0; i < PinGuard::MAX_WRONG; i++) {
    CHECK(guard.check("0000", "1111", now) == PinGuard::WRONG);
  }
  CHECK(guard.check("0000", "0000", now + PinGuard::BLOCK_MS - 1) == PinGuard::BLOCKED);
  CHECK(guard.check("0000", "0000", now + PinGuard::BLOCK_MS) == PinGuard::ACCEPTED);
}

static void startsCountingAgainAfterTheRightPin() {
  PinGuard guard;
  for (int round = 0; round < 3; round++) {
    for (int i = 1; i < PinGuard::MAX_WRONG; i++) {
      CHECK(guard.check("0000", "1111", 0) == PinGuard::WRONG);
    }
    CHECK(guard.check("0000", "0000", 0) == PinGuard::ACCEPTED);
  }
}

static void doesNotCountAMissingPin() {
  PinGuard guard;
  for (int i = 0; i < 20; i++) CHECK(guard.check("0000", "", 0) == PinGuard::MISSING);
  CHECK(guard.check("0000", "0000", 0) == PinGuard::ACCEPTED);
}

void testPinGuard() {
  acceptsOnlyDigitsOfAUsableLength();
  blocksAfterTooManyWrongPins();
  startsCountingAgainAfterTheRightPin();
  doesNotCountAMissingPin();
}
