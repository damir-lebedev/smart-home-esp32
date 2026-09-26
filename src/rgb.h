#pragma once

enum RgbMode {
  RGB_MODE_OFF = 0,
  RGB_MODE_STATIC,
  RGB_MODE_RAINBOW,
  RGB_MODE_RAINBOW_CYCLE,
  RGB_MODE_BREATHE,
  RGB_MODE_CHASE,
  RGB_MODE_COUNT
};

// Attaches the LED strip on the data pin from prefs ("ledpin", set via
// /config — different hardware revisions wire the strip to different GPIOs,
// same as relay's "invert"). Call once in setup(), before prefs are loaded
// elsewhere, so the strip is in a known (driven, blanked) state as early as
// relayForceOff() puts the relay pin in one on a relay module.
void rgbInit();

// Reads power/mode/brightness/speed/color from prefs. Call after rgbInit().
void rgbLoadConfig();

void rgbSet(bool on);

// Registers /on, /off, /toggle, /mode, /color, /brightness, /speed. Call
// only when this module's moduleType is "rgb".
void rgbRegisterRoutes();

// Blinks the strip on/off 5 times in the current color and brightness
// (white if the color is black), then goes back to the normal animation.
// Rendered by rgbLoop(); doesn't change power/mode or prefs.
void rgbTestStart();

// Advances whichever animation is currently selected and pushes it to the
// strip; rate-limited internally by rgbSpeed. Call once per loop() iteration
// unconditionally — it blanks the strip and returns immediately when off.
void rgbLoop();
