#pragma once

#include <FastLED.h>
#include <stdint.h>

// =============================================================================
// ColorStepper — Shared Rainbow & Random Color Generator
// =============================================================================
// Previously, both the transmitter and receiver sketches contained identical
// copies of rainbowColour() and randomColour(). This small helper puts that
// logic in one shared place under lib/ColorUtils/ so both targets stay in sync.
//
// (The file is named ColorStepper.h rather than ColorUtils.h because FastLED
// already has an internal file called colorutils.h, which would collide on
// case-insensitive Windows filesystems.)
// =============================================================================

namespace color_utils {

class ColorStepper {
 public:
  // Advance hue by hueStep (wrapping cleanly 0..255) and convert to RGB.
  CRGB nextRainbow(uint8_t hueStep, uint8_t value = 255);

  // Pick a random hue via FastLED random8() and convert to RGB.
  CRGB nextRandom(uint8_t value = 255);

  // Read back the most recently generated RGB color or hue without advancing.
  const CRGB& current() const { return rgb_; }
  uint8_t hue() const { return hue_; }

 private:
  CRGB rgb_{0, 0, 0};
  uint8_t hue_ = 0;
};

}  // namespace color_utils
