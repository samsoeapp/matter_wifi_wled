#include "check.h"
#include "light_inbox.h"
#include "matter_ids.h"

static LightInbox newInbox(bool on) {
  LightInbox inbox;
  inbox.reset();
  inbox.adopt(on, 200);
  return inbox;
}

static void setPower(LightInbox& inbox, bool on, uint32_t now) {
  inbox.onAttribute(MATTER_CL_ON_OFF, MATTER_AT_ON_OFF, on, now);
}

static void setLevel(LightInbox& inbox, uint8_t level, uint32_t now) {
  inbox.onAttribute(MATTER_CL_LEVEL_CTRL, MATTER_AT_CURRENT_LEVEL, level, now);
}

// Matter moves the level down and back up when a light is switched on
static void switchesOnRightAwayWithoutTheTemporaryLevel() {
  LightInbox inbox = newInbox(false);
  LightCommand command;
  setPower(inbox, true, 1000);
  setLevel(inbox, 1, 1000);
  CHECK(inbox.take(1001, true, command));
  CHECK(command.on && !command.setLevel);
  setLevel(inbox, 200, 1050);
  CHECK(!inbox.take(1100, true, command));
  CHECK(inbox.take(1350, true, command));
  CHECK(command.on && command.setLevel && command.level == 200);
  CHECK(!inbox.hasPending());
}

static void waitsForTheBrightnessWhenAskedTo() {
  LightInbox inbox = newInbox(false);
  LightCommand command;
  setPower(inbox, true, 1000);
  setLevel(inbox, 80, 1010);
  CHECK(!inbox.take(1020, false, command));
  CHECK(inbox.take(1310, false, command));
  CHECK(command.on && command.setLevel && command.level == 80);
}

static void switchesOffRightAwayAndStaysOff() {
  LightInbox inbox = newInbox(true);
  LightCommand command;
  setLevel(inbox, 1, 1000);
  setPower(inbox, false, 1001);
  CHECK(inbox.take(1002, false, command));
  CHECK(!command.on);
  setLevel(inbox, 200, 1003);
  CHECK(!inbox.take(1400, false, command));  // the level going back is no command
  CHECK(!inbox.hasPending());
}

static void keepsUpdatingWhileASliderMoves() {
  LightInbox inbox = newInbox(true);
  LightCommand command;
  int commands = 0;
  for (uint32_t t = 0; t <= 3000; t += 100) {
    setLevel(inbox, 50 + t / 100, t);
    if (inbox.take(t, true, command)) commands++;
  }
  CHECK(commands >= 2);
}

static void readsTheColorInTheModeThatWasSet() {
  LightInbox inbox = newInbox(true);
  LightCommand command;
  inbox.onAttribute(MATTER_CL_COLOR_CTRL, MATTER_AT_CURRENT_HUE, 0, 0);
  inbox.onAttribute(MATTER_CL_COLOR_CTRL, MATTER_AT_CURRENT_SAT, 254, 0);
  CHECK(inbox.take(300, true, command));
  CHECK(command.colorChange == COLOR_RGB && command.r == 255 && command.g == 0);
  CHECK(!command.setLevel);

  inbox.onAttribute(MATTER_CL_COLOR_CTRL, MATTER_AT_COLOR_TEMP, 370, 1000);
  inbox.onAttribute(MATTER_CL_COLOR_CTRL, MATTER_AT_COLOR_MODE, MATTER_CM_TEMP, 1000);
  CHECK(inbox.take(1300, true, command));
  CHECK(command.colorChange == COLOR_TEMPERATURE && command.mirek == 370);
}

void testLightInbox() {
  switchesOnRightAwayWithoutTheTemporaryLevel();
  waitsForTheBrightnessWhenAskedTo();
  switchesOffRightAwayAndStaysOff();
  keepsUpdatingWhileASliderMoves();
  readsTheColorInTheModeThatWasSet();
}
