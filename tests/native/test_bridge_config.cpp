#include "bridge_config.h"
#include "check.h"

#include <string.h>
#include <string>

static const char* parse(const std::string& text, const BridgeConfig& previous, BridgeConfig& out) {
  JsonDocument doc;
  deserializeJson(doc, text);
  return parseConfig(doc.as<JsonVariantConst>(), previous, out);
}

static const char* DESK =
    R"({"lights":[{"name":"Desk","wledHost":"10.0.0.5","mac":"aa","shareLamp":false,
        "segments":[{"id":0,"name":"Left"},{"id":2,"name":"Right"}],
        "presets":[{"id":7,"name":"Party"}]}]})";

static void sharesOnlyTheChosenParts() {
  BridgeConfig none = {}, config;
  CHECK(parse(DESK, none, config) == nullptr);
  CHECK(!config.lights[0].shareLamp);
  CHECK(config.lights[0].endpointId == 0);
  CHECK(config.partCount == 3);
  CHECK(countSharedLights(config) == 2);
  CHECK(config.parts[0].endpointId == FIRST_ENDPOINT_ID);
  CHECK(config.parts[2].kind == PART_PRESET && config.parts[2].wledId == 7);
  CHECK(config.nextEndpointId == FIRST_ENDPOINT_ID + 3);
}

static void keepsEndpointsWhenSavedAgain() {
  BridgeConfig none = {}, first, second;
  parse(DESK, none, first);
  JsonDocument doc;
  writeConfig(first, doc);
  CHECK(parseConfig(doc.as<JsonVariantConst>(), first, second) == nullptr);
  CHECK(memcmp(&first, &second, sizeof(first)) == 0);
}

static void neverReusesTheEndpointOfARemovedPart() {
  BridgeConfig none = {}, first, second, third;
  parse(DESK, none, first);
  parse(R"({"lights":[{"wledHost":"10.0.0.5","mac":"aa","shareLamp":false}]})", first, second);
  parse(R"({"lights":[{"wledHost":"10.0.0.5","mac":"aa","shareLamp":false,
           "segments":[{"id":0,"ep":1000}]}]})", second, third);
  CHECK(third.parts[0].endpointId == FIRST_ENDPOINT_ID + 3);
}

static void hidingALampKeepsItsEndpoint() {
  BridgeConfig none = {}, shown, hidden, again;
  const char* on = R"({"lights":[{"wledHost":"h","mac":"aa","shareLamp":true}]})";
  parse(on, none, shown);
  parse(R"({"lights":[{"wledHost":"h","mac":"aa","shareLamp":false}]})", shown, hidden);
  parse(on, hidden, again);
  CHECK(shown.lights[0].endpointId != 0);
  CHECK(again.lights[0].endpointId == shown.lights[0].endpointId);
}

static void removingALampDoesNotRenumberTheOthers() {
  BridgeConfig none = {}, both, one;
  parse(R"({"lights":[{"wledHost":"a"},{"wledHost":"b"}]})", none, both);
  std::string json = R"({"lights":[{"wledHost":"b","ep":)" +
                     std::to_string(both.lights[1].endpointId) + "}]}";
  parse(json, both, one);
  CHECK(one.lights[0].endpointId == both.lights[1].endpointId);
}

static void rejectsEndpointsItNeverHandedOut() {
  BridgeConfig none = {}, config;
  parse(R"({"lights":[{"wledHost":"a","ep":1},{"wledHost":"b","ep":0,
           "presets":[{"id":3,"ep":5}]}]})", none, config);
  CHECK(config.lights[0].endpointId >= FIRST_ENDPOINT_ID);
  CHECK(config.lights[0].endpointId != config.lights[1].endpointId);
  CHECK(config.parts[0].endpointId >= FIRST_ENDPOINT_ID);
}

static void explainsWhatIsWrong() {
  BridgeConfig none = {}, config;
  CHECK(parse(R"({})", none, config) != nullptr);
  CHECK(parse(R"({"lights":[{"name":"x"}]})", none, config) != nullptr);
  std::string many = R"({"lights":[{"wledHost":"h","segments":[)";
  for (int i = 0; i < MAX_SHARED_LIGHTS; i++) {
    many += (i ? ",{\"id\":" : "{\"id\":") + std::to_string(i) + "}";
  }
  CHECK(parse(many + "]}]}", none, config) != nullptr);  // the lamp itself is one too many
  CHECK(parse(many + "],\"shareLamp\":false}]}", none, config) == nullptr);
}

static void cutsLongNamesBetweenCharacters() {
  BridgeConfig none = {}, config;
  std::string name(31, 'a');
  parse(R"({"lights":[{"wledHost":"h","name":")" + name + "\u00e9\"}]}", none, config);
  CHECK(name == config.lights[0].name);
}

static void upgradeKeepsPairedLamps() {
  BridgeConfig config = {};
  config.lightCount = 3;
  const uint16_t fromMac[MAX_LIGHTS] = {3, 0, 2};  // the second lamp has no MAC
  adoptLegacyEndpoints(config, fromMac);
  CHECK(config.lights[0].endpointId == 3);
  CHECK(config.lights[2].endpointId == 2);
  CHECK(config.lights[1].endpointId == FIRST_ENDPOINT_ID);  // 3 is taken

  BridgeConfig withoutMac = {};
  withoutMac.lightCount = 2;
  const uint16_t unknown[MAX_LIGHTS] = {};
  adoptLegacyEndpoints(withoutMac, unknown);
  CHECK(withoutMac.lights[0].endpointId == 2);
  CHECK(withoutMac.lights[1].endpointId == 3);
}

void testBridgeConfig() {
  sharesOnlyTheChosenParts();
  keepsEndpointsWhenSavedAgain();
  neverReusesTheEndpointOfARemovedPart();
  hidingALampKeepsItsEndpoint();
  removingALampDoesNotRenumberTheOthers();
  rejectsEndpointsItNeverHandedOut();
  explainsWhatIsWrong();
  cutsLongNamesBetweenCharacters();
  upgradeKeepsPairedLamps();
}
