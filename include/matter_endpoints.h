/*
 * Matter WiFi WLED Bridge - Matter Endpoints
 *
 * Creates and removes the bridged devices in the esp_matter data model:
 *   - Root node (endpoint 0)  - basic device information
 *   - Aggregator (endpoint 1) - bridge container
 *   - Bridged nodes           - one per shared lamp, segment or preset
 *
 * Each bridged node has its own Bridged Device Basic Information cluster with a
 * name, so smart home apps show it as a device of its own.
 */

#pragma once

#include "matter_manager.h"

#include <esp_matter.h>

// Create the root node and the aggregator. Before esp_matter::start().
bool createMatterNode(esp_matter::attribute::callback_t onAttribute,
                      esp_matter::identification::callback_t onIdentify);

// Allow createSlotEndpoint() to use the endpoint IDs of the configuration.
// Before esp_matter::start().
void reserveEndpointIds();

// Add or remove the bridged device of a slot. After esp_matter::start().
bool createSlotEndpoint(const MatterSlot& slot, const LightConfig& light);
void removeSlotEndpoint(uint16_t endpointId);

void updateAttribute(uint16_t endpointId, uint32_t cluster, uint32_t attribute,
                     esp_matter_attr_val_t value);
