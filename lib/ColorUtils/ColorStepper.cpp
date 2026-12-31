#include "ColorStepper.h"

namespace color_utils {

CRGB ColorStepper::nextRainbow(uint8_t hueStep, uint8_t value) {
  // uint8_t addition naturally wraps around 255 -> 0 around the color wheel.
  hue_ = static_cast<uint8_t>(hue_ + hueStep);
  // hsv2rgb_rainbow gives visually balanced colors across the spectrum.
  hsv2rgb_rainbow(CHSV(hue_, 255, value), rgb_);
  return rgb_;
}

CRGB ColorStepper::nextRandom(uint8_t value) {
  hue_ = random8();
  hsv2rgb_rainbow(CHSV(hue_, 255, value), rgb_);
  return rgb_;
}

}  // namespace color_utils
