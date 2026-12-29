/*
 * Matter WiFi WLED Bridge - Pairing Codes Implementation
 *
 * Manual code and QR payload as defined in Matter Core Spec §5.1.3 / §5.1.4.
 */

#include "matter_pairing.h"

#include <stdio.h>

void buildQRPayload(uint32_t passcode, uint16_t discriminator, char *out, size_t outLen) {
  static const char kBase38[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ-.";

  const uint16_t vendor_id   = 0xFFF1;
  const uint16_t product_id  = 0x8000;
  const uint8_t  flow        = 0;
  const uint16_t rendezvous  = 4; // OnNetwork

  uint8_t buf[12] = {};
  uint64_t lo = 0, hi = 0;
  lo |= ((uint64_t)(vendor_id)  & 0xFFFF) << 3;
  lo |= ((uint64_t)(product_id) & 0xFFFF) << 19;
  lo |= ((uint64_t)(flow)       & 0x3)    << 35;
  lo |= ((uint64_t)(rendezvous) & 0xFFF)  << 37;
  lo |= ((uint64_t)(discriminator & 0xFFF)) << 49;
  lo |= ((uint64_t)(passcode & 0x7)) << 61;
  hi  = (uint64_t)(passcode >> 3) & 0xFFFFFF;
  for (int i = 0; i < 8; i++) buf[i] = (lo >> (8*i)) & 0xFF;
  for (int i = 0; i < 3; i++) buf[8+i] = (hi >> (8*i)) & 0xFF;

  char encoded[20] = {};
  int pos = 0;
  for (int i = 0; i < 9; i += 3) {
    uint32_t val = buf[i] | ((uint32_t)buf[i+1] << 8) | ((uint32_t)buf[i+2] << 16);
    for (int j = 0; j < 5; j++) { encoded[pos++] = kBase38[val % 38]; val /= 38; }
  }
  uint32_t val = buf[9] | ((uint32_t)buf[10] << 8);
  for (int j = 0; j < 3; j++) { encoded[pos++] = kBase38[val % 38]; val /= 38; }
  encoded[pos] = '\0';

  snprintf(out, outLen, "MT:%s", encoded);
}

void buildManualCode(uint32_t passcode, uint16_t discriminator, char *out, size_t outLen) {
  uint32_t chunk1 = (discriminator >> 10) & 0x3;
  uint32_t chunk2 = ((discriminator & 0x300) << 6) | (passcode & 0x3FFF);
  uint32_t chunk3 = (passcode >> 14) & 0x1FFF;

  char digits[11];
  snprintf(digits, sizeof(digits), "%01lu%05lu%04lu",
           (unsigned long)chunk1, (unsigned long)chunk2, (unsigned long)chunk3);

  // Verhoeff check digit
  static const uint8_t kD[10][10] = {
    {0,1,2,3,4,5,6,7,8,9},{1,2,3,4,0,6,7,8,9,5},{2,3,4,0,1,7,8,9,5,6},
    {3,4,0,1,2,8,9,5,6,7},{4,0,1,2,3,9,5,6,7,8},{5,9,8,7,6,0,4,3,2,1},
    {6,5,9,8,7,1,0,4,3,2},{7,6,5,9,8,2,1,0,4,3},{8,7,6,5,9,3,2,1,0,4},
    {9,8,7,6,5,4,3,2,1,0},
  };
  static const uint8_t kP[8][10] = {
    {0,1,2,3,4,5,6,7,8,9},{1,5,7,6,2,8,3,0,9,4},{5,8,0,3,7,9,6,1,4,2},
    {8,9,1,6,0,4,3,5,2,7},{9,4,5,3,1,2,6,8,7,0},{4,2,8,6,5,7,3,9,0,1},
    {2,7,9,3,8,0,6,4,1,5},{7,0,4,6,9,1,3,2,5,8},
  };
  static const uint8_t kInv[10] = {0,4,3,2,1,5,6,7,8,9};

  uint8_t c = 0;
  for (int i = 9; i >= 0; i--) {
    int p = 10 - 1 - i;
    c = kD[c][kP[(p + 1) % 8][digits[i] - '0']];
  }
  uint8_t check = kInv[c];

  snprintf(out, outLen, "%s%u", digits, check);
}
