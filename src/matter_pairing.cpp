/*
 * Matter WiFi WLED Bridge - Pairing Codes Implementation
 *
 * Manual code and QR payload as defined in Matter Core Spec §5.1.3 / §5.1.4.
 */

#include "matter_pairing.h"

#include <stdio.h>

static const size_t QR_BYTES = 11;

// Appends the lowest `count` bits of a value, lowest bit first
static void putBits(uint8_t *bytes, uint8_t& position, uint32_t value, uint8_t count) {
  for (uint8_t i = 0; i < count; i++, position++) {
    if ((value >> i) & 1) bytes[position / 8] |= 1 << (position % 8);
  }
}

// Every 3 bytes become 5 characters, the 2 that remain become 4
static void encodeBase38(const uint8_t *bytes, char *out) {
  static const char LETTERS[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ-.";
  for (size_t i = 0; i < QR_BYTES; i += 3) {
    bool isWhole = i + 3 <= QR_BYTES;
    uint32_t value = bytes[i] | (bytes[i + 1] << 8);
    if (isWhole) value |= static_cast<uint32_t>(bytes[i + 2]) << 16;
    for (uint8_t j = 0; j < (isWhole ? 5 : 4); j++) {
      *out++ = LETTERS[value % 38];
      value /= 38;
    }
  }
  *out = '\0';
}

void buildQRPayload(uint32_t passcode, uint16_t discriminator, char *out, size_t outLen) {
  uint8_t bytes[QR_BYTES] = {};
  uint8_t position = 0;
  putBits(bytes, position, 0, 3);        // version
  putBits(bytes, position, 0xFFF1, 16);  // vendor ID
  putBits(bytes, position, 0x8000, 16);  // product ID
  putBits(bytes, position, 0, 2);        // standard pairing flow
  putBits(bytes, position, 4, 8);        // found on the network, not over Bluetooth
  putBits(bytes, position, discriminator, 12);
  putBits(bytes, position, passcode, 27);  // the last 4 bits stay empty

  char encoded[20];
  encodeBase38(bytes, encoded);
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
