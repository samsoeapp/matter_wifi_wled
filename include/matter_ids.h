/*
 * Matter WiFi WLED Bridge - Matter Cluster and Attribute IDs
 *
 * From the Matter Application Cluster Specification.
 */

#pragma once

#include <stdint.h>

static constexpr uint32_t MATTER_CL_ON_OFF     = 0x0006;
static constexpr uint32_t MATTER_CL_LEVEL_CTRL = 0x0008;
static constexpr uint32_t MATTER_CL_COLOR_CTRL = 0x0300;
static constexpr uint32_t MATTER_CL_BDBI       = 0x0039;  // Bridged Device Basic Information

// On/Off cluster
static constexpr uint32_t MATTER_AT_ON_OFF = 0x0000;

// Level Control cluster
static constexpr uint32_t MATTER_AT_CURRENT_LEVEL = 0x0000;

// Color Control cluster
static constexpr uint32_t MATTER_AT_CURRENT_HUE    = 0x0000;
static constexpr uint32_t MATTER_AT_CURRENT_SAT    = 0x0001;
static constexpr uint32_t MATTER_AT_CURRENT_X      = 0x0003;
static constexpr uint32_t MATTER_AT_CURRENT_Y      = 0x0004;
static constexpr uint32_t MATTER_AT_COLOR_TEMP     = 0x0007;
static constexpr uint32_t MATTER_AT_COLOR_MODE     = 0x0008;
static constexpr uint32_t MATTER_AT_ENH_COLOR_MODE = 0x4001;

// Bridged Device Basic Information cluster
static constexpr uint32_t MATTER_AT_NODE_LABEL = 0x0005;
static constexpr uint32_t MATTER_AT_REACHABLE  = 0x0011;

// Color mode values (Matter spec §3.2.7.10)
static constexpr uint8_t MATTER_CM_HS   = 0;  // Hue/Saturation
static constexpr uint8_t MATTER_CM_XY   = 1;  // CIE x/y
static constexpr uint8_t MATTER_CM_TEMP = 2;  // Color Temperature
