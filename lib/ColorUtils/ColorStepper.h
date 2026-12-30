#pragma once

#include <FastLED.h>
#include <stdint.h>

namespace color_utils {

class ColorStepper {
 public:
  // Advance hue by hueStep and update the current rainbow-mapped RGB color.
  CRGB nextRainbow(uint8_t hueStep, uint8_t value = 255);

  // Pick a random hue via FastLED random8() and update the current RGB color.
  CRGB nextRandom(uint8_t value = 255);

  const CRGB& current() const { return rgb_; }
  uint8_t hue() const { return hue_; }

 private:
  CRGB rgb_{0, 0, 0};
  uint8_t hue_ = 0;
};

}  // namespace color_utils
