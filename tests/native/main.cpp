// Runs the tests of the modules that need no hardware. Built by test_native.py.

#include "check.h"

int failedChecks = 0;

void testBridgeConfig();
void testLightInbox();
void testLogRing();
void testMatterPairing();
void testPinGuard();
void testWledProtocol();
void testWebSocketFrames();

int main() {
  testBridgeConfig();
  testLightInbox();
  testLogRing();
  testMatterPairing();
  testPinGuard();
  testWledProtocol();
  testWebSocketFrames();
  if (failedChecks == 0) printf("all passed\n");
  return failedChecks == 0 ? 0 : 1;
}
