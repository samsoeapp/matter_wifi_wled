/*
 * Matter WiFi WLED Bridge - Pairing Codes
 */

#pragma once

#include <stddef.h>
#include <stdint.h>

// 11-digit code to type into a smart home app
void buildManualCode(uint32_t passcode, uint16_t discriminator, char *out, size_t outLen);

// Text behind the QR code (MT:XXXXX format)
void buildQRPayload(uint32_t passcode, uint16_t discriminator, char *out, size_t outLen);
