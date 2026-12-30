#pragma once

#include <stdint.h>

namespace wing_hal {

class PwmInput {
 public:
  void begin(uint8_t pin);
  uint16_t readUs() const;
};

}  // namespace wing_hal
