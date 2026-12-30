#include "PwmInput.h"

#if defined(__AVR__)
#include <Arduino.h>

namespace wing_hal {

namespace {

uint8_t gPwmPin = 0;
volatile uint16_t gPwmValueUs = 0;

void pwmChangeIsr() {
  static uint32_t prevTime = 0;
  static bool gotRising = false;
  uint32_t now = micros();
  if (digitalRead(gPwmPin) == HIGH) {
    prevTime = now;
    gotRising = true;
  } else if (gotRising) {
    uint32_t pulse = now - prevTime;
    if (pulse <= UINT16_MAX) {
      gPwmValueUs = static_cast<uint16_t>(pulse);
    }
    gotRising = false;
  }
}

}  // namespace

void PwmInput::begin(uint8_t pin) {
  gPwmPin = pin;
  pinMode(gPwmPin, INPUT_PULLUP);
  attachInterrupt(digitalPinToInterrupt(gPwmPin), pwmChangeIsr, CHANGE);
}

uint16_t PwmInput::readUs() const {
  noInterrupts();
  uint16_t val = gPwmValueUs;
  interrupts();
  return val;
}

}  // namespace wing_hal
#endif  // defined(__AVR__)
