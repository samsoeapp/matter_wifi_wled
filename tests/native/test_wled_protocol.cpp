#include "check.h"
#include "wled_protocol.h"

#include <string>

static const char* TWO_SEGMENTS =
    R"({"on":true,"bri":128,"ps":4,"pl":-1,"seg":[
        {"id":0,"on":true,"bri":255,"cct":127,"fx":9,"pal":2,"sx":10,"ix":20,"col":[[255,0,0],[0,0,0]]},
        {"id":3,"on":false,"bri":100,"cct":127,"fx":0,"pal":0,"sx":10,"ix":20,"col":[[0,0,255],[0,0,0]]}]})";

static WledState stateFrom(std::string text) {
  JsonDocument filter, doc;
  buildStateFilter(filter);
  deserializeJson(doc, text, DeserializationOption::Filter(filter));
  WledState state;
  CHECK(readWledState(doc.as<JsonVariantConst>(), state));
  return state;
}

static LightConfig lightOf(LightType type) {
  LightConfig light = {};
  setDefaultOptions(light);
  light.type = type;
  return light;
}

static LightCommand switchTo(bool on) {
  LightCommand command = {};
  command.on = on;
  return command;
}

static std::string send(const LightCommand& command, int segment, const LightConfig& light,
                        WledState& state) {
  JsonDocument payload;
  applyCommand(command, segment, light, state, payload);
  std::string text;
  serializeJson(payload, text);
  return text;
}

static void showsLampAndSegmentsSeparately() {
  WledState state = stateFrom(TWO_SEGMENTS);
  LightView view;
  CHECK(viewLight(state, WHOLE_LAMP, LIGHT_TYPE_RGB, view) && view.on && view.level == 127);
  CHECK(viewLight(state, 0, LIGHT_TYPE_RGB, view) && view.on && view.level == 254);
  CHECK(viewLight(state, 3, LIGHT_TYPE_RGB, view) && !view.on && view.color.b == 255);
  CHECK(!viewLight(state, 1, LIGHT_TYPE_RGB, view));
}

static void switchingASegmentLeavesTheOthersAlone() {
  WledState state = stateFrom(TWO_SEGMENTS);
  CHECK(send(switchTo(true), 3, lightOf(LIGHT_TYPE_RGB), state) ==
        R"({"seg":[{"id":3,"on":true}]})");
  CHECK(send(switchTo(false), 0, lightOf(LIGHT_TYPE_RGB), state) ==
        R"({"seg":[{"id":0,"on":false}]})");
}

static void aSegmentOfADarkLampLightsUpAlone() {
  WledState state = stateFrom(TWO_SEGMENTS);
  state.on = false;
  CHECK(send(switchTo(true), 3, lightOf(LIGHT_TYPE_RGB), state) ==
        R"({"seg":[{"id":0,"on":false},{"id":3,"on":true}],"on":true})");
  CHECK(send(switchTo(true), 0, lightOf(LIGHT_TYPE_RGB), state) ==
        R"({"seg":[{"id":0,"on":true}]})");  // the next one must not undo that
}

static void aLampWithOnlyDarkSegmentsWakesThem() {
  WledState state = stateFrom(TWO_SEGMENTS);
  state.segments[0].on = false;
  LightView view;
  viewLight(state, WHOLE_LAMP, LIGHT_TYPE_RGB, view);
  CHECK(!view.on);
  CHECK(send(switchTo(true), WHOLE_LAMP, lightOf(LIGHT_TYPE_RGB), state) ==
        R"({"on":true,"seg":[{"id":0,"on":true},{"id":3,"on":true}]})");
}

static void aColorKeepsTheEffectOnlyWhenAsked() {
  LightCommand green = switchTo(true);
  green.colorChange = COLOR_RGB;
  green.g = 255;
  LightConfig light = lightOf(LIGHT_TYPE_RGB);
  WledState state = stateFrom(TWO_SEGMENTS);
  CHECK(send(green, 0, light, state) == R"({"seg":[{"id":0,"on":true,"col":[[0,255,0]],"fx":0}]})");
  light.keepEffect = true;
  CHECK(send(green, 0, light, state) == R"({"seg":[{"id":0,"on":true,"col":[[0,255,0]]}]})");
}

static void warmWhiteUsesTheWhiteLedsAndReadsBackTheSame() {
  LightCommand warm = switchTo(true);
  warm.colorChange = COLOR_TEMPERATURE;
  warm.mirek = 370;
  WledState state = stateFrom(TWO_SEGMENTS);
  CHECK(send(warm, 0, lightOf(LIGHT_TYPE_RGBCCT), state) ==
        R"({"seg":[{"id":0,"on":true,"cct":25,"col":[[0,0,0,255]],"fx":0}]})");
  LightView view;
  viewLight(state, 0, LIGHT_TYPE_RGBCCT, view);
  CHECK(view.mirek >= 365 && view.mirek <= 375);
}

static void brightnessSurvivesTheRoundTrip() {
  for (int level = 2; level <= 254; level++) {
    WledState state = stateFrom(TWO_SEGMENTS);
    LightCommand command = switchTo(true);
    command.setLevel = true;
    command.level = level;
    send(command, WHOLE_LAMP, lightOf(LIGHT_TYPE_RGB), state);
    LightView view;
    viewLight(state, WHOLE_LAMP, LIGHT_TYPE_RGB, view);
    CHECK(view.level == level);
  }
}

static void anUndeliveredColorIsNotLost() {
  LightCommand pending = switchTo(true);
  pending.colorChange = COLOR_RGB;
  pending.r = 9;
  mergeCommand(pending, switchTo(false));
  CHECK(!pending.on && pending.colorChange == COLOR_RGB && pending.r == 9);
}

static void aPresetStaysOnWhileOnlyTheBrightnessChanges() {
  std::string dimmed = TWO_SEGMENTS;
  dimmed.replace(dimmed.find("\"bri\":128"), 9, "\"bri\":20");
  dimmed.replace(dimmed.find("\"ps\":4"), 6, "\"ps\":-1");
  std::string recolored = dimmed;
  recolored.replace(recolored.find("[255,0,0]"), 9, "[255,9,0]");

  PresetTracker preset;
  preset.update(stateFrom(TWO_SEGMENTS), true);
  CHECK(preset.active() == 4);
  preset.update(stateFrom(dimmed), true);
  CHECK(preset.active() == 4);
  preset.update(stateFrom(recolored), true);
  CHECK(preset.active() == -1);

  preset.update(stateFrom(TWO_SEGMENTS), false);
  preset.update(stateFrom(dimmed), false);
  CHECK(preset.active() == -1);
}

void testWledProtocol() {
  showsLampAndSegmentsSeparately();
  switchingASegmentLeavesTheOthersAlone();
  aSegmentOfADarkLampLightsUpAlone();
  aLampWithOnlyDarkSegmentsWakesThem();
  aColorKeepsTheEffectOnlyWhenAsked();
  warmWhiteUsesTheWhiteLedsAndReadsBackTheSame();
  brightnessSurvivesTheRoundTrip();
  anUndeliveredColorIsNotLost();
  aPresetStaysOnWhileOnlyTheBrightnessChanges();
}
