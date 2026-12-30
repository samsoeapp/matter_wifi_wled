/*
 * Matter WiFi WLED Bridge - System Metrics Implementation
 */

#include "system_metrics.h"

#include <Arduino.h>
#include <esp_heap_caps.h>
#include <esp_ota_ops.h>
#include <esp_system.h>
#include <esp_timer.h>
#include <esp_wifi.h>
#include <freertos/idf_additions.h>
#include <nvs.h>
#include <soc/soc_caps.h>

static const uint32_t MIN_SAMPLE_US = 200 * 1000;
static const uint32_t MAX_SAMPLE_US = 15 * 1000 * 1000;

struct IdleSample {
  uint32_t atUs;
  uint32_t idleUs[portNUM_PROCESSORS];
};

static IdleSample takeIdleSample() {
  IdleSample sample;
  sample.atUs = static_cast<uint32_t>(esp_timer_get_time());
  for (int core = 0; core < portNUM_PROCESSORS; core++) {
    sample.idleUs[core] = ulTaskGetIdleRunTimeCounterForCore(core);
  }
  return sample;
}

// The time a core didn't spend in its idle task
static void addProcessorLoad(JsonArray load) {
  static IdleSample previous = {};
  uint32_t age = static_cast<uint32_t>(esp_timer_get_time()) - previous.atUs;
  if (previous.atUs == 0 || age > MAX_SAMPLE_US) {
    previous = takeIdleSample();
    age = 0;
  }
  if (age < MIN_SAMPLE_US) vTaskDelay(pdMS_TO_TICKS((MIN_SAMPLE_US - age) / 1000) + 1);

  IdleSample current = takeIdleSample();
  uint32_t elapsed = current.atUs - previous.atUs;
  for (int core = 0; core < portNUM_PROCESSORS; core++) {
    uint32_t idle = min(current.idleUs[core] - previous.idleUs[core], elapsed);
    load.add(100 - static_cast<uint32_t>(100ULL * idle / elapsed));
  }
  previous = current;
}

static void addMemory(JsonObject memory, uint32_t capabilities) {
  memory["total"] = heap_caps_get_total_size(capabilities);
  memory["free"] = heap_caps_get_free_size(capabilities);
  memory["lowest"] = heap_caps_get_minimum_free_size(capabilities);
  memory["largestBlock"] = heap_caps_get_largest_free_block(capabilities);
}

static const char* restartReason() {
  switch (esp_reset_reason()) {
    case ESP_RST_POWERON:  return "Power on";
    case ESP_RST_SW:       return "Restart or update";
    case ESP_RST_PANIC:    return "Crash";
    case ESP_RST_INT_WDT:
    case ESP_RST_TASK_WDT:
    case ESP_RST_WDT:      return "It got stuck";
    case ESP_RST_BROWNOUT: return "Power supply too weak";
    default:               return "Other";
  }
}

void readSystemMetrics(JsonDocument& doc) {
  addProcessorLoad(doc["cpu"]["load"].to<JsonArray>());
  doc["cpu"]["mhz"] = getCpuFrequencyMhz();
#if SOC_TEMP_SENSOR_SUPPORTED
  doc["temperature"] = static_cast<int>(lroundf(temperatureRead()));
#endif

  addMemory(doc["memory"].to<JsonObject>(), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  if (heap_caps_get_total_size(MALLOC_CAP_SPIRAM) > 0) {
    addMemory(doc["extraMemory"].to<JsonObject>(), MALLOC_CAP_SPIRAM);
  }

  nvs_stats_t nvs;
  if (nvs_get_stats(nullptr, &nvs) == ESP_OK) {
    doc["settings"]["used"] = nvs.used_entries;
    doc["settings"]["total"] = nvs.total_entries;
  }

  static const uint32_t firmwareSize = ESP.getSketchSize();
  doc["firmware"]["used"] = firmwareSize;
  doc["firmware"]["total"] = esp_ota_get_running_partition()->size;

  wifi_ap_record_t network;
  if (esp_wifi_sta_get_ap_info(&network) == ESP_OK) doc["signal"] = network.rssi;
  doc["uptime"] = static_cast<uint32_t>(esp_timer_get_time() / 1000000);
  doc["restartReason"] = restartReason();
}
