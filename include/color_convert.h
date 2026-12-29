/*
 * Matter WiFi WLED Bridge - Color Conversions
 *
 * Between the color models of Matter (hue/saturation, CIE xy, mireds) and the
 * RGB values WLED uses. Pure functions, no hardware access.
 */

#pragma once

#include <stdint.h>

// Range of color temperatures offered to Matter controllers
static const uint16_t MIREK_COOLEST = 153;  // 6536 K
static const uint16_t MIREK_WARMEST = 500;  // 2000 K

// CIE xy of daylight white in Matter units
static const uint16_t WHITE_POINT_X = 20413;
static const uint16_t WHITE_POINT_Y = 21477;

void hsvToRGB(uint8_t matterHue, uint8_t matterSat, uint8_t &r, uint8_t &g, uint8_t &b);
void mirekToRGB(uint16_t mirek, uint8_t &r, uint8_t &g, uint8_t &b);
void xyToRGB(uint16_t zclX, uint16_t zclY, uint8_t &r, uint8_t &g, uint8_t &b);
void rgbToXY(uint8_t r, uint8_t g, uint8_t b, uint16_t &zclX, uint16_t &zclY);
void rgbToMatterHS(uint8_t r, uint8_t g, uint8_t b, uint8_t &matterHue, uint8_t &matterSat);
