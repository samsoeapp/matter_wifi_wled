#include "check.h"
#include "matter_pairing.h"

#include <string.h>

// The text differs from Espressif's published example MT:Y.K9042C00KA0648G00 for
// the same IDs and passcode only in how the device is found: network, not Bluetooth
static void buildsCodesThatMatterAppsAccept() {
  char code[28];
  buildQRPayload(20202021, 3840, code, sizeof(code));
  CHECK(strcmp(code, "MT:Y.K90AFN00KA0648G00") == 0);
  buildManualCode(20202021, 3840, code, sizeof(code));
  CHECK(strcmp(code, "34970112332") == 0);
}

void testMatterPairing() {
  buildsCodesThatMatterAppsAccept();
}
