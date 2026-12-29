/*
 * Matter WiFi WLED Bridge - Color Conversions Implementation
 */

#include "color_convert.h"

#include <algorithm>
#include <math.h>

using std::max;
using std::min;

// ── HSV to RGB conversion ───────────────────────────────────────────────────
void hsvToRGB(uint8_t matterHue, uint8_t matterSat,
                     uint8_t &r, uint8_t &g, uint8_t &b) {
  // Matter hue: 0-254 → 0-360 degrees
  // Matter sat: 0-254 → 0-1.0
  float h = (static_cast<float>(matterHue) / 254.0f) * 360.0f;
  float s = static_cast<float>(matterSat) / 254.0f;
  float v = 1.0f;  // brightness handled separately

  float c = v * s;
  float x = c * (1.0f - fabsf(fmodf(h / 60.0f, 2.0f) - 1.0f));
  float m = v - c;
  float rf, gf, bf;

  if (h < 60)       { rf = c; gf = x; bf = 0; }
  else if (h < 120) { rf = x; gf = c; bf = 0; }
  else if (h < 180) { rf = 0; gf = c; bf = x; }
  else if (h < 240) { rf = 0; gf = x; bf = c; }
  else if (h < 300) { rf = x; gf = 0; bf = c; }
  else              { rf = c; gf = 0; bf = x; }

  r = static_cast<uint8_t>((rf + m) * 255.0f);
  g = static_cast<uint8_t>((gf + m) * 255.0f);
  b = static_cast<uint8_t>((bf + m) * 255.0f);
}

// ── Color temperature (mirek) to RGB conversion ─────────────────────────────
void mirekToRGB(uint16_t mirek, uint8_t &r, uint8_t &g, uint8_t &b) {
  if (mirek < 153) mirek = 153;   // 6536K (cool daylight)
  if (mirek > 500) mirek = 500;   // 2000K (warm candle)

  float kelvin = 1000000.0f / static_cast<float>(mirek);
  float temp = kelvin / 100.0f;

  float rf, gf, bf;

  // Red
  if (temp <= 66.0f) {
    rf = 255.0f;
  } else {
    rf = 329.698727446f * powf(temp - 60.0f, -0.1332047592f);
  }

  // Green
  if (temp <= 66.0f) {
    gf = 99.4708025861f * logf(temp) - 161.1195681661f;
  } else {
    gf = 288.1221695283f * powf(temp - 60.0f, -0.0755148492f);
  }

  // Blue
  if (temp >= 66.0f) {
    bf = 255.0f;
  } else if (temp <= 19.0f) {
    bf = 0.0f;
  } else {
    bf = 138.5177312231f * logf(temp - 10.0f) - 305.0447927307f;
  }

  auto clamp = [](float v) -> float { return v < 0.0f ? 0.0f : (v > 255.0f ? 255.0f : v); };
  rf = clamp(rf);
  gf = clamp(gf);
  bf = clamp(bf);

  // Normalize so max channel = 255
  float maxC = rf;
  if (gf > maxC) maxC = gf;
  if (bf > maxC) maxC = bf;
  if (maxC > 0.001f) {
    float scale = 255.0f / maxC;
    r = static_cast<uint8_t>(rf * scale + 0.5f);
    g = static_cast<uint8_t>(gf * scale + 0.5f);
    b = static_cast<uint8_t>(bf * scale + 0.5f);
  } else {
    r = g = b = 255;  // Fallback: white
  }
}

// ── CIE 1931 XY <-> RGB conversions ────────────────────────────────────────

// sRGB gamut triangle vertices in CIE 1931 xy
static constexpr float SRGB_RX = 0.6400f, SRGB_RY = 0.3300f;
static constexpr float SRGB_GX = 0.3000f, SRGB_GY = 0.6000f;
static constexpr float SRGB_BX = 0.1500f, SRGB_BY = 0.0600f;
static constexpr float D65_X   = 0.3127f, D65_Y   = 0.3290f;

// 2D cross product: (a - o) x (b - o)
static inline float cross2d(float ox, float oy,
                             float ax, float ay,
                             float bx, float by) {
  return (ax - ox) * (by - oy) - (ay - oy) * (bx - ox);
}

// Test if point (px,py) is inside the sRGB gamut triangle
static bool inSRGBGamut(float px, float py) {
  float d1 = cross2d(px, py, SRGB_RX, SRGB_RY, SRGB_GX, SRGB_GY);
  float d2 = cross2d(px, py, SRGB_GX, SRGB_GY, SRGB_BX, SRGB_BY);
  float d3 = cross2d(px, py, SRGB_BX, SRGB_BY, SRGB_RX, SRGB_RY);
  bool hasNeg = (d1 < 0) || (d2 < 0) || (d3 < 0);
  bool hasPos = (d1 > 0) || (d2 > 0) || (d3 > 0);
  return !(hasNeg && hasPos);
}

// Intersect ray (p1 -> p2) with line segment (p3, p4).
// Returns parametric t along the ray, or -1 if no valid intersection.
static float raySegIntersect(float x1, float y1, float x2, float y2,
                              float x3, float y3, float x4, float y4) {
  float denom = (x1 - x2) * (y3 - y4) - (y1 - y2) * (x3 - x4);
  if (fabsf(denom) < 1e-10f) return -1.0f;
  float t = ((x1 - x3) * (y3 - y4) - (y1 - y3) * (x3 - x4)) / denom;
  float u = -((x1 - x2) * (y1 - y3) - (y1 - y2) * (x1 - x3)) / denom;
  return (u >= 0.0f && u <= 1.0f && t >= 0.0f) ? t : -1.0f;
}

// Map an out-of-gamut CIE xy point into the sRGB gamut by projecting from
// D65 white through the target point onto the gamut boundary. This preserves
// hue while clipping saturation — the standard approach for LED output.
static void mapToSRGBGamut(float &x, float &y) {
  if (inSRGBGamut(x, y)) return;

  // Edges of the sRGB triangle: R-G, G-B, B-R
  const float edges[][4] = {
    {SRGB_RX, SRGB_RY, SRGB_GX, SRGB_GY},
    {SRGB_GX, SRGB_GY, SRGB_BX, SRGB_BY},
    {SRGB_BX, SRGB_BY, SRGB_RX, SRGB_RY},
  };

  float bestT = -1.0f;
  float bestX = x, bestY = y;
  for (int i = 0; i < 3; i++) {
    float t = raySegIntersect(D65_X, D65_Y, x, y,
                               edges[i][0], edges[i][1],
                               edges[i][2], edges[i][3]);
    if (t > 0.0f && t <= 1.0f && t > bestT) {
      bestT = t;
      bestX = D65_X + t * (x - D65_X);
      bestY = D65_Y + t * (y - D65_Y);
    }
  }
  x = bestX;
  y = bestY;
}

void xyToRGB(uint16_t zclX, uint16_t zclY,
                    uint8_t &r, uint8_t &g, uint8_t &b) {
  float x = static_cast<float>(zclX) / 65279.0f;
  float y = static_cast<float>(zclY) / 65279.0f;
  if (y < 0.001f) y = 0.001f;

  // Map out-of-gamut xy into sRGB triangle (controllers may use wider gamuts)
  mapToSRGBGamut(x, y);

  float Y = 1.0f;
  float X = (Y / y) * x;
  float Z = (Y / y) * (1.0f - x - y);

  float rf = X * 3.2404542f + Y * -1.5371385f + Z * -0.4985314f;
  float gf = X * -0.9692660f + Y * 1.8760108f + Z * 0.0415560f;
  float bf = X * 0.0556434f + Y * -0.2040259f + Z * 1.0572252f;

  // Clamp negative channels to 0 (out-of-gamut handling)
  if (rf < 0.0f) rf = 0.0f;
  if (gf < 0.0f) gf = 0.0f;
  if (bf < 0.0f) bf = 0.0f;

  // Normalize so max channel = 1.0 BEFORE gamma — preserves channel ratios
  // (clamping to [0,1] before gamma would destroy ratios for saturated colors)
  float maxC = rf;
  if (gf > maxC) maxC = gf;
  if (bf > maxC) maxC = bf;
  if (maxC > 0.001f) {
    rf /= maxC; gf /= maxC; bf /= maxC;
  }

  auto reverseGamma = [](float v) -> float {
    return v <= 0.0031308f ? 12.92f * v : 1.055f * powf(v, 1.0f / 2.4f) - 0.055f;
  };
  rf = reverseGamma(rf); gf = reverseGamma(gf); bf = reverseGamma(bf);

  r = static_cast<uint8_t>(rf * 255.0f + 0.5f);
  g = static_cast<uint8_t>(gf * 255.0f + 0.5f);
  b = static_cast<uint8_t>(bf * 255.0f + 0.5f);
}

void rgbToXY(uint8_t r, uint8_t g, uint8_t b,
                    uint16_t &zclX, uint16_t &zclY) {
  // Apply sRGB gamma to get linear values
  auto applyGamma = [](float v) -> float {
    v /= 255.0f;
    return (v <= 0.04045f) ? v / 12.92f : powf((v + 0.055f) / 1.055f, 2.4f);
  };
  float rf = applyGamma(static_cast<float>(r));
  float gf = applyGamma(static_cast<float>(g));
  float bf = applyGamma(static_cast<float>(b));

  // sRGB to CIE XYZ (D65)
  float X = rf * 0.4124564f + gf * 0.3575761f + bf * 0.1804375f;
  float Y = rf * 0.2126729f + gf * 0.7151522f + bf * 0.0721750f;
  float Z = rf * 0.0193339f + gf * 0.1191920f + bf * 0.9503041f;

  float sum = X + Y + Z;
  if (sum < 0.0001f) {
    // Black — use D65 white point
    zclX = static_cast<uint16_t>(D65_X * 65279.0f + 0.5f);
    zclY = static_cast<uint16_t>(D65_Y * 65279.0f + 0.5f);
    return;
  }
  float cx = X / sum;
  float cy = Y / sum;
  zclX = static_cast<uint16_t>(cx * 65279.0f + 0.5f);
  zclY = static_cast<uint16_t>(cy * 65279.0f + 0.5f);
}

// ── RGB to Matter hue/saturation ────────────────────────────────────────────
void rgbToMatterHS(uint8_t r, uint8_t g, uint8_t b,
                           uint8_t &matterHue, uint8_t &matterSat) {
  uint8_t maxC = max(r, max(g, b));
  uint8_t minC = min(r, min(g, b));
  matterSat = (maxC == 0) ? 0
            : (uint8_t)(((uint16_t)(maxC - minC) * 254U) / maxC);

  matterHue = 0;
  if (maxC != minC) {
    float delta = (float)(maxC - minC);
    float hf;
    if      (r == maxC) hf = fmodf((float)(g - b) / delta, 6.0f);
    else if (g == maxC) hf = ((float)(b - r) / delta) + 2.0f;
    else                hf = ((float)(r - g) / delta) + 4.0f;
    if (hf < 0.0f) hf += 6.0f;
    uint16_t raw = (uint16_t)(hf / 6.0f * 254.0f + 0.5f);
    matterHue = (raw > 254) ? 254 : (uint8_t)raw;
  }
}
