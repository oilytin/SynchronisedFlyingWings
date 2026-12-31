#pragma once

#include <stdint.h>

// =============================================================================
// WingHal/PwmInput — RC Receiver Pulse-Width Measurement Interface
// =============================================================================
// Measures standard 50 Hz RC servo PWM pulses (typically 1000..2000 us) in the
// background using a hardware pin interrupt, so loop() never blocks waiting
// like Arduino's pulseIn() would.
//
// Only the interface lives here. The chip-specific implementation sits in
// PwmInput_Avr.cpp (and future boards like ESP32 can add PwmInput_Esp32.cpp
// without changing receiver/main.cpp).
// =============================================================================

namespace wing_hal {

class PwmInput {
 public:
  // Attaches the hardware interrupt to `pin` (must be interrupt-capable, e.g. D2 on Nano).
  void begin(uint8_t pin);

  // Safely reads the most recently measured pulse width in microseconds.
  uint16_t readUs() const;
};

}  // namespace wing_hal
