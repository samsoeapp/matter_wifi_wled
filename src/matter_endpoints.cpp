/*
 * Matter WiFi WLED Bridge - Matter Endpoints Implementation
 */

#include "matter_endpoints.h"
#include "color_convert.h"
#include "matter_ids.h"

#include <esp_matter_core.h>
#include <nvs.h>

namespace bdbi = esp_matter::cluster::bridged_device_basic_information;
namespace color_feature = esp_matter::cluster::color_control::feature;

static esp_matter::node_t *mNode = nullptr;
static esp_matter::endpoint_t *mAggregator = nullptr;

// Above every ID that ConfigStore will hand out in practice
static const uint16_t RESERVED_ENDPOINT_IDS = 0xFFF0;

bool createMatterNode(esp_matter::attribute::callback_t onAttribute,
                      esp_matter::identification::callback_t onIdentify) {
  // The node label makes controllers show a meaningful name for the bridge
  // instead of "TEST_PRODUCT" or "Matter Device".
  esp_matter::node::config_t nodeCfg;
  strlcpy(nodeCfg.root_node.basic_information.node_label, "Matter WLED Bridge",
          sizeof(nodeCfg.root_node.basic_information.node_label));
  mNode = esp_matter::node::create(&nodeCfg, onAttribute, onIdentify);
  if (!mNode) {
    ESP_LOGE("Matter", "Node creation failed");
    return false;
  }

  esp_matter::endpoint::aggregator::config_t aggregatorCfg;
  mAggregator = esp_matter::endpoint::aggregator::create(
      mNode, &aggregatorCfg, esp_matter::ENDPOINT_FLAG_NONE, nullptr);
  if (!mAggregator) {
    ESP_LOGE("Matter", "Aggregator endpoint creation failed");
    return false;
  }
  return true;
}

// The SDK only recreates an endpoint with a chosen ID below its stored "lowest
// unused endpoint ID". The IDs are managed by ConfigStore, so lift that limit.
void reserveEndpointIds() {
  nvs_handle_t handle;
  if (nvs_open("esp_matter_kvs", NVS_READWRITE, &handle) != ESP_OK) {
    ESP_LOGE("Matter", "Can't reserve endpoint IDs");
    return;
  }
  uint16_t stored = 0;
  nvs_get_u16(handle, "min_uu_ep_id", &stored);
  if (stored != RESERVED_ENDPOINT_IDS) {
    nvs_set_u16(handle, "min_uu_ep_id", RESERVED_ENDPOINT_IDS);
    nvs_commit(handle);
  }
  nvs_close(handle);
}

// ── Bridged devices ──────────────────────────────────────────────────────────

static esp_err_t addColorLight(esp_matter::endpoint_t *endpoint) {
  esp_matter::endpoint::extended_color_light::config_t config;
  config.on_off.on_off                     = true;
  config.level_control.current_level       = 254;
  config.color_control.color_mode          = MATTER_CM_HS;
  config.color_control.enhanced_color_mode = MATTER_CM_HS;
  config.color_control.color_temperature.color_temp_physical_min_mireds = MIREK_COOLEST;
  config.color_control.color_temperature.color_temp_physical_max_mireds = MIREK_WARMEST;
  config.color_control.color_temperature.couple_color_temp_to_level_min_mireds = MIREK_COOLEST;

  esp_err_t err = esp_matter::endpoint::extended_color_light::add(endpoint, &config);
  if (err != ESP_OK) return err;

  // Offer both hue/saturation and CIE xy, so every controller finds a color
  // model it supports
  esp_matter::cluster_t *color = esp_matter::cluster::get(endpoint, MATTER_CL_COLOR_CTRL);
  if (!color) return ESP_FAIL;
  color_feature::hue_saturation::config_t hueSaturation;
  hueSaturation.current_hue        = 0;
  hueSaturation.current_saturation = 0;
  err = color_feature::hue_saturation::add(color, &hueSaturation);
  if (err != ESP_OK) return err;

  color_feature::xy::config_t xy;
  xy.current_x = WHITE_POINT_X;
  xy.current_y = WHITE_POINT_Y;
  return color_feature::xy::add(color, &xy);
}

// A plug-in unit rather than a light: "turn on all lights" must not activate
// every preset.
static esp_err_t addPresetSwitch(esp_matter::endpoint_t *endpoint) {
  esp_matter::endpoint::on_off_plugin_unit::config_t config;
  return esp_matter::endpoint::on_off_plugin_unit::add(endpoint, &config);
}

static const char* productName(MatterSlotKind kind) {
  if (kind == SLOT_PRESET) return "WLED Preset";
  return kind == SLOT_SEGMENT ? "WLED Segment" : "WLED Light";
}

// Stays the same for the lifetime of the bridged device, controllers use it to
// recognise duplicates
static void buildUniqueId(const MatterSlot& slot, const LightConfig& light, char *out,
                          size_t size) {
  if (slot.kind == SLOT_LAMP && light.mac[0] != '\0') {
    snprintf(out, size, "wled-%s", light.mac);
  } else {
    snprintf(out, size, "wled-ep-%u", slot.endpointId);
  }
}

static void describeDevice(esp_matter::endpoint_t *endpoint, const MatterSlot& slot,
                           const LightConfig& light) {
  esp_matter::cluster_t *info = esp_matter::cluster::get(endpoint, MATTER_CL_BDBI);
  if (!info) return;

  char text[33];
  strlcpy(text, slot.name, sizeof(text));
  bdbi::attribute::create_node_label(info, text, strlen(text));
  strlcpy(text, productName(slot.kind), sizeof(text));
  bdbi::attribute::create_product_name(info, text, strlen(text));
  buildUniqueId(slot, light, text, sizeof(text));
  bdbi::attribute::create_unique_id(info, text, strlen(text));
}

bool createSlotEndpoint(const MatterSlot& slot, const LightConfig& light) {
  esp_matter::endpoint::bridged_node::config_t config;
  config.bridged_device_basic_information.reachable = true;
  esp_matter::endpoint_t *endpoint = esp_matter::endpoint::bridged_node::resume(
      mNode, &config, esp_matter::ENDPOINT_FLAG_BRIDGE, slot.endpointId, nullptr);
  if (!endpoint) {
    ESP_LOGE("Matter", "'%s': can't create endpoint %u", slot.name, slot.endpointId);
    return false;
  }
  esp_matter::endpoint::set_parent_endpoint(endpoint, mAggregator);

  esp_err_t err = slot.kind == SLOT_PRESET ? addPresetSwitch(endpoint) : addColorLight(endpoint);
  if (err == ESP_OK) {
    describeDevice(endpoint, slot, light);
    err = esp_matter::endpoint::enable(endpoint);
  }
  if (err != ESP_OK) {
    ESP_LOGE("Matter", "'%s': can't set up endpoint %u (0x%x)", slot.name, slot.endpointId, err);
    esp_matter::endpoint::destroy(mNode, endpoint);
    return false;
  }
  ESP_LOGI("Matter", "'%s' is endpoint %u", slot.name, slot.endpointId);
  return true;
}

void removeSlotEndpoint(uint16_t endpointId) {
  esp_matter::endpoint_t *endpoint = esp_matter::endpoint::get(mNode, endpointId);
  if (!endpoint) return;
  if (esp_matter::endpoint::destroy(mNode, endpoint) != ESP_OK) {
    ESP_LOGE("Matter", "Can't remove endpoint %u", endpointId);
  }
}

void updateAttribute(uint16_t endpointId, uint32_t cluster, uint32_t attribute,
                     esp_matter_attr_val_t value) {
  esp_matter::attribute::update(endpointId, cluster, attribute, &value);
}
