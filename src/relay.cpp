#include "relay.h"
#include "globals.h"
#include "ws_events.h"

// Most relay boards are active-LOW (LOW = energized/ON). Some hardware
// revisions wire it the other way around; "invert" in prefs lets a single
// shared firmware image drive either without special-casing it network-wide.
static bool relayInverted = false;

static int activeLevel() {
  return relayInverted ? HIGH : LOW;
}

static int idleLevel() {
  return relayInverted ? LOW : HIGH;
}

void relayLoadConfig() {
  relayInverted = prefs.getBool("invert", false);
}

void relayForceOff() {
  pinMode(RELAY_PIN, OUTPUT);
  digitalWrite(RELAY_PIN, idleLevel());
}

void relayApplyState() {
  digitalWrite(RELAY_PIN, relayState ? activeLevel() : idleLevel());
}

void relaySet(bool on) {
  relayState = on;
  digitalWrite(RELAY_PIN, relayState ? activeLevel() : idleLevel());
  prefs.putBool("relay", relayState);
  broadcastPowerState(WiFi.localIP().toString(), relayState);
}

void relaySetInverted(bool inverted) {
  relayInverted = inverted;
  prefs.putBool("invert", relayInverted);
  relayApplyState();
}

bool relayIsInverted() {
  return relayInverted;
}

void relayRegisterRoutes() {
  server.on("/on", HTTP_GET, [](AsyncWebServerRequest* r) {
    relaySet(true);
    r->send(200, "text/plain; charset=utf-8", "ON");
  });

  server.on("/off", HTTP_GET, [](AsyncWebServerRequest* r) {
    relaySet(false);
    r->send(200, "text/plain; charset=utf-8", "OFF");
  });

  server.on("/toggle", HTTP_GET, [](AsyncWebServerRequest* r) {
    relaySet(!relayState);
    r->send(200, "text/plain; charset=utf-8", relayState ? "ON" : "OFF");
  });
}

static const uint8_t TEST_TOGGLES = 10;  // 5 x (on + off)
static const unsigned long TEST_STEP_MS = 500;
static uint8_t testTogglesLeft = 0;
static unsigned long testLastStep = 0;

void relayTestStart() {
  testTogglesLeft = TEST_TOGGLES;
  testLastStep = millis() - TEST_STEP_MS;  // first step on the next loop()
}

void relayTestLoop() {
  if (testTogglesLeft == 0) return;
  if (millis() - testLastStep < TEST_STEP_MS) return;
  testLastStep = millis();

  testTogglesLeft--;
  if (testTogglesLeft == 0) {
    relayApplyState();
    return;
  }
  // Odd steps on, even steps off, independent of the current relayState.
  digitalWrite(RELAY_PIN, (testTogglesLeft % 2) ? activeLevel() : idleLevel());
}
